"""HTTP LAN transport. No retries for commands that may already have sent IR."""
import ipaddress
import json
import math
import time
import urllib.error
import urllib.request
from urllib.parse import urlencode, urlsplit

MULTI = "smartir-multi-ac-chat-1"


class DeviceError(RuntimeError):
    def __init__(self, message, *, status_code=None):
        super().__init__(message)
        self.status_code = status_code


class DeviceTimeout(DeviceError):
    """The LAN request timed out before the response was received."""


def validate_url(raw):
    if not isinstance(raw, str):
        raise ValueError("Địa chỉ ESP32 không hợp lệ.")
    raw = raw.strip().rstrip("/")
    parsed = urlsplit(raw)
    try:
        address = ipaddress.ip_address(parsed.hostname or "")
        port = parsed.port or 80
    except ValueError:
        raise ValueError("Nhập IP nội bộ của ESP32, ví dụ http://192.168.1.50.") from None
    if (parsed.scheme != "http" or parsed.username or parsed.password or parsed.path
            or parsed.query or parsed.fragment or address.version != 4
            or not (address.is_private or address.is_loopback)
            or address.is_unspecified or address.is_multicast or not 1 <= port <= 65535):
        raise ValueError("Dùng địa chỉ HTTP IPv4 trong mạng nội bộ, không có đường dẫn.")
    return raw


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


class HttpDevice:
    def __init__(self, url, key, timeout=3):
        self.url = validate_url(url)
        self.key = key
        self.timeout = timeout
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())

    def request(self, path, body=None, form=False):
        data = None if body is None else (urlencode(body) if form else json.dumps(body)).encode()
        request = urllib.request.Request(self.url + path, data=data, headers={
            "Content-Type": "application/x-www-form-urlencoded" if form else "application/json", "X-AC-Key": self.key})
        try:
            with self.opener.open(request, timeout=self.timeout) as response:
                raw = response.read(32769)
                if len(raw) > 32768:
                    raise DeviceError("Phản hồi ESP32 quá lớn.")
                result = json.loads(raw)
        except urllib.error.HTTPError as error:
            status_code = error.code
            try:
                message = json.loads(error.read(4096)).get("message", f"HTTP {error.code}")
            except (ValueError, AttributeError):
                message = f"HTTP {error.code}"
            finally:
                error.close()
            if status_code in (401, 403):
                raise DeviceError("Thông tin kết nối với thiết bị không khớp. Mở Kết nối thiết bị để kiểm tra lại.") from None
            raise DeviceError(str(message), status_code=status_code) from None
        except (OSError, ValueError, urllib.error.URLError) as error:
            reason = getattr(error, "reason", error)
            timed_out = isinstance(reason, TimeoutError)
            if timed_out:
                message = "Thiết bị chưa phản hồi kịp."
            elif isinstance(error, ValueError):
                message = "Chưa đọc được dữ liệu trả về từ thiết bị."
            else:
                message = "Chưa liên lạc được với thiết bị."
            message += " Bạn kiểm tra nguồn điện và bảo đảm máy tính cùng mạng Wi-Fi với thiết bị."
            if body is not None:
                message += " Yêu cầu vừa gửi có thể đã được thực hiện. Kiểm tra trạng thái máy trước khi gửi lại."
            error_type = DeviceTimeout if timed_out else DeviceError
            raise error_type(message) from error
        if not isinstance(result, dict):
            raise DeviceError("ESP32 trả dữ liệu không đúng định dạng.")
        return result

    def people_frames(self, after):
        try:
            return self.request(f"/api/people?after={after}")
        except DeviceError as error:
            if error.status_code == 404:
                raise DeviceError("ESP32 chưa có API cảm biến qua Wi-Fi. Nạp bản SmartIR Multi-AC mới.") from None
            raise

    def people_setup(self, action, **values):
        return self.request("/api/people", {"action": action, **values}, form=True)

    def status(self):
        data = self.request("/api/status")
        if data.get("firmware") not in ("iot-ir-ac-hybrid-chat-1", "ac-chat-link-test-1", MULTI) or not isinstance(data.get("boot_id"), str):
            raise DeviceError("Phần mềm trên thiết bị chưa tương thích với ứng dụng. Liên hệ bên cung cấp để cập nhật thiết bị.")
        if not isinstance(data.get("state"), dict):
            raise DeviceError("Thiếu trạng thái thiết bị.")
        return data

    def execute(self, command, request_id, expected_target=None, before_send=None):
        before = self.status()
        if expected_target is not None:
            state = before.get('state') or {}
            actual_target = (before.get('boot_id'), state.get('slot'), state.get('profile'),
                             (before.get('capabilities') or {}).get('generation'))
            if actual_target != expected_target:
                raise DeviceError('Thiết bị hoặc hồ sơ đã thay đổi trước khi gửi; chưa phát lệnh tự động.')
        if before["firmware"] == MULTI:
            if command.action == "cancel_learn":
                return self.multi_command(before, "cancel_setup", request_id)
            if command.action not in ("power", "temperature", "adjust_temperature", "fan"):
                raise DeviceError("Dùng mục Hồ sơ để học remote hoặc thử mã.")
            self.validate_control(before, command)
            value = str(command.value).lower()
            if before_send is not None and not before_send():
                return {"status": "held"}
            reply = self.multi_command(before, command.action, request_id,
                                       value=value, slot=before["state"].get("slot", -1))
            if reply.get("status") != "sent" or reply.get("ir_sent") is not True:
                raise DeviceError("ESP32 chưa xác nhận phát IR.")
            if command.action in ("temperature", "adjust_temperature"):
                previous = before["state"].get("temperature")
                known = type(previous) in (int, float) and math.isfinite(previous)
                target = command.value if command.action == "temperature" else previous + command.value if known else None
                if target is not None:
                    # This is the requested setpoint, not a room measurement or
                    # confirmation from the air conditioner.
                    reply["requested_temperature"] = target
                    if known:
                        reply["previous_temperature"] = previous
            return reply
        if command.action == "fan":
            raise DeviceError("Chỉnh quạt cần firmware SmartIR Multi-AC.")
        link_test = before.get("firmware") == "ac-chat-link-test-1"
        if link_test and command.action != "test":
            raise DeviceError("Bo đang chạy firmware test kết nối. Nhập ‘test’; bản này không điều khiển điều hòa.")
        if not link_test and command.action == "test":
            raise DeviceError("Lệnh test cần firmware ESP32_Link_Test.")
        if command.action in ("learn", "cancel_learn"):
            raise DeviceError("Chatbot dùng profile có sẵn của firmware hybrid, không học lại qua HTTP. Nếu cần bổ sung mã, dùng Serial: learn cool_XX; pairing dùng lệnh pair như trước.")
        reply = self.request("/api/command", {"action": command.action, "value": command.value,
                             "request_id": request_id, "boot_id": before["boot_id"]})
        if reply.get("request_id") != request_id or reply.get("boot_id") != before["boot_id"]:
            raise DeviceError("Không xác nhận được phiên/kết quả lệnh. Kiểm tra máy trước khi gửi lại.")
        if reply.get("ok") is not True:
            raise DeviceError(reply.get("message", "ESP32 từ chối lệnh."))
        if reply.get("status") not in ("sent", "learning", "cancelled", "tested"):
            raise DeviceError("ESP32 chưa xác nhận thực hiện lệnh. Kiểm tra máy trước khi gửi lại.")
        if reply.get("status") == "sent" and reply.get("ir_sent") is not True:
            raise DeviceError("ESP32 chưa xác nhận đã phát IR. Kiểm tra máy trước khi gửi lại.")
        if command.action == "test" and (reply.get("received") is not True or reply.get("executed") is not True or reply.get("gpio_readback") != 1):
            raise DeviceError("Phản hồi test chưa xác nhận thực hiện GPIO.")
        return reply

    @staticmethod
    def validate_control(before, command):
        """Per-profile preflight shared by chat and future control sources.

        Firmware remains authoritative, including power-toggle handling. Missing
        capabilities on an older firmware never imply native or RAW support.
        """
        caps = before.get("capabilities")
        if not isinstance(caps, dict):
            return
        state = before["state"]
        target = command.value if command.action == "temperature" else state.get("temperature")
        if command.action == "adjust_temperature":
            if type(target) not in (int, float) or not math.isfinite(target):
                raise DeviceError("Chưa biết nhiệt độ đang yêu cầu. Bạn đặt một mức cụ thể trước, ví dụ ‘đặt 26 độ’.")
            target += command.value
        low, high = caps.get("temp_min"), caps.get("temp_max")
        if command.action in ("temperature", "adjust_temperature") and type(low) is int and type(high) is int:
            if not low <= target <= high:
                raise DeviceError(f"Hồ sơ này hỗ trợ nhiệt độ từ {low} đến {high}°C. Bạn chọn một mức trong khoảng này nhé.")
        mask = caps.get("fan_mask")
        if command.action == "fan" and type(mask) is int and not mask & (1 << command.value):
            names = ("Auto", "thấp", "vừa", "cao")
            allowed = ", ".join(name for i, name in enumerate(names) if mask & (1 << i))
            raise DeviceError(f"Hồ sơ này chưa hỗ trợ mức quạt bạn chọn. Mức đang có: {allowed or 'chưa xác định'}.")
        if caps.get("backend") != "raw":
            return
        if caps.get("raw_needs_carrier"):
            raise DeviceError("Hồ sơ RAW chưa có cấu hình sóng mang để phát. Cần hoàn tất cấu hình hồ sơ trước.")
        samples = caps.get("states")
        if not isinstance(samples, list):
            return
        baseline = caps.get("baseline") or {}
        if target is None:
            target = baseline.get("temperature")
        fan = command.value if command.action == "fan" else state.get("fan")
        if fan is None:
            fan = baseline.get("fan")
        off = command.action == "power" and command.value is False
        known = any(isinstance(sample, dict) and (sample.get("power") is False if off else
                    sample.get("power") is True and sample.get("temperature") == target and sample.get("fan") == fan)
                    for sample in samples)
        if not known:
            names = ("Auto", "thấp", "vừa", "cao")
            choices = sorted({f"{row['temperature']:g}°C/quạt {names[row['fan']]}" for row in samples
                              if isinstance(row, dict) and row.get("power") is True
                              and type(row.get("temperature")) in (int, float)
                              and type(row.get("fan")) is int and 0 <= row["fan"] < 4})
            raise DeviceError("Hồ sơ RAW chỉ phát lại tổ hợp đã học, chưa có mẫu cho yêu cầu này. "
                              + ("Các tổ hợp đang có: " + "; ".join(choices) + ". " if choices else "")
                              + "Cần học thêm trạng thái phù hợp hoặc dùng hồ sơ giao thức đã nhận dạng.")

    def multi_command(self, before, action, request_id, **fields):
        if before["firmware"] != MULTI:
            raise DeviceError("Cần kết nối firmware SmartIR Multi-AC.")
        reply = self.request("/api/command", {
            "action": action, "request_id": request_id, "boot_id": before["boot_id"], **fields
        }, form=True)
        if reply.get("request_id") != request_id or reply.get("boot_id") != before["boot_id"]:
            raise DeviceError("Phiên ESP32 đã đổi. Kiểm tra trạng thái trước khi gửi lại.")
        if reply.get("ok") is not True:
            raise DeviceError(reply.get("message", "ESP32 từ chối lệnh."))
        return reply


class Simulator:
    def __init__(self, *, keep_setpoint=False):
        self.keep_setpoint = keep_setpoint
        self.state = {"power": None, "temperature": None, "learning": None,
                      "learned_slots": [], "last_learn": None, "last_learn_ok": None,
                      "room_temperature": None}
        self.due = 0

    def status(self):
        if self.state["learning"] and time.monotonic() >= self.due:
            slot = self.state["learning"]
            if slot not in self.state["learned_slots"]:
                self.state["learned_slots"].append(slot)
            self.state.update(learning=None, last_learn=slot, last_learn_ok=True)
        return {"firmware": "iot-ir-ac-hybrid-chat-1", "boot_id": "simulation", "state": dict(self.state), "simulated": True}

    def execute(self, command, request_id):
        self.status()
        if command.action == "test":
            raise DeviceError("Bài TEST này cần kết nối ESP32 thật; không tạo kết quả mô phỏng.")
        if self.state["learning"] and command.action != "cancel_learn":
            raise DeviceError("Đang học remote. Hủy học hoặc chờ học xong trước khi điều khiển.")
        action, value = command.action, command.value
        status = "sent"
        if action == "learn":
            self.state.update(learning=value, last_learn=value, last_learn_ok=None)
            self.due = time.monotonic() + 4
            status = "learning"
        elif action == "cancel_learn":
            self.state.update(learning=None, last_learn_ok=False)
            status = "cancelled"
        elif action == "power":
            self.state["power"] = value
            if value and not self.keep_setpoint:
                self.state["temperature"] = None
        elif action == "temperature":
            self.state.update(temperature=value, power=True)
        elif action == "fan":
            self.state["fan_name"] = ("Auto", "Thấp", "Vừa", "Cao")[value]
        elif action == "adjust_temperature":
            current = self.state["temperature"]
            if current is None:
                raise DeviceError("Chưa biết nhiệt độ đặt. Hãy nhập ‘đặt 26 độ’ trước.")
            if not 16 <= current + value <= 30:
                raise DeviceError("Nhiệt độ sau điều chỉnh phải nằm trong 16–30°C.")
            self.state.update(temperature=current + value, power=True)
        return {"ok": True, "status": status, "request_id": request_id, "boot_id": "simulation",
                "state": dict(self.state), "ir_sent": False, "simulated": True}
