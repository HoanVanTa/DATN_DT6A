"""Local AC chat and room sensor server. Python 3.10+."""
import argparse
import ipaddress
import importlib.util
from collections import OrderedDict, deque
from datetime import datetime, timedelta, timezone
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import socket
import sqlite3
import ssl
import sys
from tempfile import TemporaryDirectory
import threading
import time
import uuid
import webbrowser
from urllib.parse import parse_qs, urlencode, urlsplit

from commands import Command, CommandError, HELP as COMMAND_HELP, describe, normalize, parse
from conversation import CONFIG_HELP, CONTROL, LEARNING_STEPS, PROFILE, HELP as GUIDE_REQUESTS, USER_GUIDE, answer_for_step, check_remote_press, guidance_for, is_press_confirmation, step_message
from device import DeviceError, DeviceTimeout, HttpDevice, Simulator, validate_url, MULTI
from suggestions import propose
from people_service import PEOPLE_ROOT, PeopleService
from room_control import RoomControl
from room_demo import RoomDemo
from remote_preview import RemotePreview
from web_auth import AuthError, SESSION_SECONDS, WebAuth

ROOT = Path(__file__).resolve().parent


class Controller:
    def __init__(self, config_path=None, *, demo=False):
        if demo and config_path is None:
            raise ValueError("Phiên demo cần thư mục dữ liệu riêng.")
        self.config_path = config_path or ROOT / "data" / "config.json"
        self.demo = demo
        self.config = {"mode": "simulation", "device_url": "", "api_key": ""}
        if not demo and self.config_path.exists():
            self.config.update(json.loads(self.config_path.read_text(encoding="utf-8")))
        self.simulator = RemotePreview() if demo else Simulator()
        self.lock = threading.Lock()
        self.log = deque(maxlen=200)
        self.replies = OrderedDict()
        self.command_choices = OrderedDict()
        self.room = None
        self.activity_clock_target = None

    def public_config(self):
        return {"mode": self.config["mode"], "device_url": self.config["device_url"], "target_firmware": "SmartIR Multi-AC",
                "has_api_key": bool(self.config["api_key"]), **({"demo": True} if self.demo else {})}

    def device(self):
        return self.simulator if self.config["mode"] == "simulation" else HttpDevice(
            self.config["device_url"], self.config["api_key"])

    def status(self, press_context=None, *, device_status=None):
        try:
            device = self.device() if device_status is None else None
            data = device.status() if device is not None else device_status
            if device is not None and self.config["mode"] == "hardware" and data.get("activity_history") is True:
                target = self.config["device_url"], data["boot_id"]
                if self.activity_clock_target != target:
                    self.activity_clock_target = target
                    try:
                        device.request("/api/board/time", {"unix_seconds": str(int(time.time()))}, form=True)
                    except DeviceError:
                        pass
            if self.demo or data.get("firmware") == MULTI:
                data["guidance"] = guidance_for(data)
                if press_context is not None:
                    data["press_feedback"] = check_remote_press(press_context, data)
            return {**data, "online": True, "config": self.public_config(),
                    **({"automation": self.room.status_snapshot(data)} if self.room else {})}
        except (ValueError, DeviceError) as error:
            return {"online": False, "state": None, "message": str(error), "config": self.public_config(),
                    **({"automation": self.room.status_snapshot(None)} if self.room else {})}

    def configure(self, body):
        if self.demo:
            raise ValueError("Bản xem trước sử dụng dữ liệu giả lập.")
        mode = body.get("mode")
        if mode not in ("simulation", "hardware"):
            raise ValueError("Chọn mô phỏng hoặc ESP32 thật.")
        url = body.get("device_url", "")
        key = body.get("api_key")
        if key is None:
            key = self.config["api_key"]
        if not isinstance(key, str) or len(key) > 128:
            raise ValueError("API key không hợp lệ.")
        if mode == "hardware":
            url = validate_url(url)
            if len(key) < 16 or not key.isascii() or any(ord(c) < 33 or ord(c) > 126 for c in key):
                raise ValueError("API key cần 16–128 ký tự ASCII không có khoảng trắng, giống chat_wifi_private.h của ESP32.")
        elif not isinstance(url, str):
            raise ValueError("Địa chỉ không hợp lệ.")
        checked = HttpDevice(url, key).status() if mode == "hardware" else None
        new_config = {"mode": mode, "device_url": url, "api_key": key, "target_firmware": "SmartIR Multi-AC"}
        self.config_path.parent.mkdir(parents=True, exist_ok=True)
        temporary = self.config_path.with_suffix(".tmp")
        temporary.write_text(json.dumps(new_config, ensure_ascii=False, indent=2), encoding="utf-8")
        os.replace(temporary, self.config_path)
        if self.room:
            self.room.manual_override('Bạn vừa thay đổi kết nối thiết bị')
        self.config = new_config
        return self.status(device_status=checked)

    def choice_target(self, status):
        state = status.get("state") or {}
        return (self.config["mode"], self.config["device_url"], status.get("boot_id"), state.get("slot"), state.get("profile"))

    def offer_choices(self, text, status):
        if not status.get("online") or status.get("configuring"):
            return []
        if (self.demo or status.get("firmware") == MULTI) and (status.get("state") or {}).get("slot", -1) < 0:
            return []
        options = []
        for label, canonical in propose(text):
            command = parse(canonical)
            if command.action == "adjust_temperature" and (status.get("state") or {}).get("temperature") is None:
                continue
            try:
                HttpDevice.validate_control(status, command)
            except DeviceError:
                continue
            options.append({"label": label, "text": canonical})
        if not options:
            return []
        token = secrets.token_urlsafe(24)
        self.command_choices[token] = (time.monotonic() + 120, self.choice_target(status), [o["text"] for o in options])
        while len(self.command_choices) > 64:
            self.command_choices.popitem(last=False)
        return [{**option, "token": token} for option in options[:3]]

    def consume_choice(self, token, text):
        if not isinstance(token, str) or len(token) > 64:
            raise ValueError("Lựa chọn không hợp lệ. Bạn nhập lại câu yêu cầu nhé.")
        proposal = self.command_choices.pop(token, None)
        if not proposal or proposal[0] < time.monotonic() or text not in proposal[2]:
            raise ValueError("Lựa chọn đã hết hạn hoặc đã dùng. Bạn nhập lại câu yêu cầu để xem gợi ý mới.")
        current = self.status()
        if not current.get("online") or current.get("configuring") or self.choice_target(current) != proposal[1]:
            raise ValueError("Thiết bị hoặc hồ sơ đã thay đổi. Bạn nhập lại câu yêu cầu cho máy đang chọn.")

    def chat(self, text, identity, context=None, press_context=None, suggestion_token=None):
        if not isinstance(identity, str) or len(identity) > 64 or not identity:
            raise ValueError("Thiếu mã tin nhắn hợp lệ.")
        if identity in self.replies:
            previous_text, reply = self.replies[identity]
            if text != previous_text:
                raise ValueError("Mã tin nhắn đã được sử dụng cho nội dung khác.")
            return reply
        ok, action, detail, unrecognized = True, None, None, False
        try:
            if suggestion_token is not None:
                self.consume_choice(suggestion_token, text)
            contextual = self.room.reply(text) if self.room else None
            if contextual is None:
                contextual = self.context_reply(text, context, press_context)
            if contextual is not None:
                message, action, detail = contextual
            else:
                message, action, detail = self.control_reply(text)
        except CommandError as error:
            ok, message, unrecognized = False, str(error), True
        except (DeviceError, ValueError) as error:
            ok, message = False, str(error)
        status = self.status()
        choices = self.offer_choices(text, status) if unrecognized else []
        if choices:
            if message.startswith("Tôi chưa hiểu câu này."):
                message = "Mình chưa hiểu rõ ý bạn. Bạn chọn lệnh phù hợp bên dưới nhé. Chưa gửi lệnh điều khiển."
            else:
                message += "\nBạn có thể chọn lệnh phù hợp bên dưới. Chưa gửi lệnh điều khiển."
        result = {"ok": ok, "message": message, "action": action, "result": detail,
                  "status": status, "suggestions": choices, "time": datetime.now(timezone(timedelta(hours=7))).isoformat(timespec="seconds")}
        self.replies[identity] = (text, result)
        if len(self.replies) > 128:
            self.replies.popitem(last=False)
        self.log.append({"time": result["time"], "text": text, "ok": ok, "action": action,
                         "mode": self.config["mode"], "message": message})
        return result

    def context_reply(self, text, context, press_context=None):
        if not isinstance(text, str) or not text.strip() or len(text) > 300:
            raise CommandError("Nhập một câu từ 1 đến 300 ký tự.")
        answer = normalize(text)
        if answer in CONFIG_HELP:
            return "Chọn mục bạn muốn xem trong khung Hướng dẫn cấu hình bên dưới.", "show_config_guide", None
        if answer in GUIDE_REQUESTS:
            return USER_GUIDE, "show_help", None
        if answer in PROFILE:
            return "Chọn hãng và đặt tên máy trong khung Tạo hồ sơ bên dưới. Model có thể bỏ qua nếu bạn chưa biết nhé.", "show_profiles", None
        if answer in CONTROL:
            return "Bạn chọn hồ sơ của máy muốn dùng rồi bấm Bắt đầu điều khiển nhé.", "show_control", None
        if self.config["mode"] != "hardware" and not self.demo:
            return None
        current = self.status()
        if not current["online"] or (current.get("firmware") != MULTI and not self.demo):
            return None
        phase = current.get("phase", "idle")
        if not self.demo and not current.get("configuring") and current["state"].get("slot", -1) >= 0:
            sync = {"may dang bat": "sync_on", "dieu hoa dang bat": "sync_on", "dang bat": "sync_on",
                    "may van bat": "sync_on", "may van dang bat": "sync_on", "may da bat": "sync_on",
                    "may dang tat": "sync_off", "dieu hoa dang tat": "sync_off", "dang tat": "sync_off",
                    "may da tat": "sync_off"}.get(answer)
            if sync:
                if context is not None and context != {"boot_id": current["boot_id"], "phase": phase,
                                                       "sequence": current["event"]["sequence"]}:
                    raise ValueError("Trạng thái hoặc hồ sơ đã thay đổi. Kiểm tra máy đang chọn rồi báo lại trạng thái nhé.")
                reply = self.setup({"action": sync, "boot_id": current["boot_id"],
                                    "sequence": current["event"]["sequence"]})
                return "Đã đồng bộ theo trạng thái bạn quan sát. Bạn nhập lại lệnh muốn dùng; bước đồng bộ không phát IR.", sync, reply["result"]
            if answer in ("may chua tat", "chua tat duoc", "tat chua duoc", "may khong nhan lenh", "chua nhan lenh"):
                return ("ESP32 có thể đã phát IR nhưng chưa có phản hồi xác nhận từ điều hòa. "
                        "Bạn kiểm tra LED đang hướng vào mắt nhận. Nếu máy vẫn đang bật, nhập ‘Máy đang bật’ để đồng bộ, "
                        "rồi gửi ‘Tắt điều hòa’ một lần. Mình không tự lặp POWER vì một số remote dùng lệnh đảo trạng thái.",
                        "power_feedback", None)
        expected = press_context or context
        if is_press_confirmation(text) and (
            phase in LEARNING_STEPS or isinstance(expected, dict) and
            isinstance(expected.get("phase"), str) and expected["phase"] in LEARNING_STEPS
        ):
            expected = expected or {"boot_id": current["boot_id"], "phase": phase,
                                    "sequence": current["event"]["sequence"]}
            result = check_remote_press(expected, current)
            return result["message"], "check_press", result
        setup_action = answer_for_step(text, phase)
        if setup_action:
            if context is not None and context != {
                "boot_id": current["boot_id"], "phase": phase,
                "sequence": current["event"]["sequence"],
            }:
                raise ValueError("Bước hướng dẫn đã thay đổi. Đọc câu hỏi mới rồi trả lời lại.")
            reply = self.setup({"action": setup_action, "boot_id": current["boot_id"],
                                "sequence": current["event"]["sequence"]})
            status = reply["status"]
            message = step_message(status) if status.get("configuring") else reply["result"]["message"]
            return message, setup_action, reply["result"]
        if current.get("configuring") and answer not in ("status", "trang thai", "xem trang thai"):
            return step_message(current), "setup_guidance", None
        if answer in ("co", "khong", "xong", "san sang"):
            return "Hiện chưa có câu hỏi đang chờ câu trả lời này. Bạn có thể chọn Tạo hồ sơ hoặc nhập lệnh điều khiển.", "show_profiles", None
        return None

    def manual_control(self, body):
        action, value = body.get("action"), body.get("value")
        limits = {"temperature": (16, 30), "adjust_temperature": (-5, 5), "fan": (0, 3)}
        if action == "power":
            valid = type(value) is bool
        else:
            valid = isinstance(action, str) and action in limits and type(value) is int and limits[action][0] <= value <= limits[action][1]
            if action == "adjust_temperature" and value == 0:
                valid = False
        if not valid:
            raise ValueError("Lệnh điều hòa không hợp lệ.")
        message, label, result = self.control_reply(Command(action, value))
        return {"message": message, "action": label, "result": result, "status": self.status()}

    def control_reply(self, text):
        action, detail = None, None
        command = parse(text) if isinstance(text, str) else text
        action = describe(command)
        if command.action == "help":
            message = COMMAND_HELP if self.demo else COMMAND_HELP + " Mở Hồ sơ để chọn máy."
            if self.room:
                message += " Bạn cũng có thể hỏi ‘hiện có bao nhiêu người’, ‘cảm biến đang hoạt động không’ hoặc ‘quy tắc tự động theo số người’."
        elif command.action == "status":
            current = self.status()
            if not current["online"]:
                raise DeviceError(current["message"])
            s = current["state"]
            if self.demo and s["slot"] < 0:
                return "Chưa có hồ sơ điều hòa. Chọn Tạo hồ sơ để bắt đầu học mã remote.", action, detail
            power = "bật" if s.get("power") is True else "tắt" if s.get("power") is False else "chưa biết"
            temp = f'{s["temperature"]}°C' if s.get("temperature") is not None else "chưa biết"
            if self.demo:
                return f"Trên web, điều hòa đang {power}. Nhiệt độ đặt {temp}, quạt {s['fan_name']}.", action, detail
            message = f"Trạng thái yêu cầu: {power}. Nhiệt độ đặt: {temp}. "
            if type(s.get("fan")) is int and 0 <= s["fan"] < 4:
                message += "Quạt: " + ("Auto", "thấp", "vừa", "cao")[s["fan"]] + ". "
            message += "Đây là dữ liệu mô phỏng." if self.config["mode"] == "simulation" else "Chưa có xác nhận vật lý từ điều hòa."
        else:
            if self.room and command.action in ('power', 'temperature', 'adjust_temperature', 'fan'):
                self.room.manual_override()
            detail = self.device().execute(command, "chat-" + uuid.uuid4().hex)
            if detail["status"] == "tested":
                message = (f"ESP32 xác nhận nhận và thực hiện TEST. Mã: {detail['request_id']}. "
                           f"Lần thực hiện: {detail['test_count']}. GPIO {detail['gpio']} đọc lại = {detail['gpio_readback']}. "
                           "GPIO được bật 2 giây. Đây là test kết nối, không phát IR.")
            elif detail["status"] == "learning":
                message = ("Mô phỏng đang học mã; sẽ hoàn tất sau khoảng 4 giây." if self.config["mode"] == "simulation" else
                           "ESP32 đang chờ 20 giây. Chĩa remote gốc vào mắt thu GPIO4 rồi bấm đúng trạng thái cần học. "
                           "Với mã nhiệt độ: chọn COOL, quạt AUTO và đúng nhiệt độ trên remote.")
            elif detail["status"] == "cancelled":
                message = "Đã hủy học remote."
            elif detail["status"] == "updated":
                message = detail["message"]
            elif self.demo:
                state = detail["state"]
                if command.action == "power":
                    message = "Đã bật điều hòa trên giao diện." if state["power"] else "Đã tắt điều hòa trên giao diện."
                    if state["power"]:
                        message += f" Nhiệt độ đặt {state['temperature']}°C."
                elif command.action in ("temperature", "adjust_temperature"):
                    message = f"Đã đặt nhiệt độ {state['temperature']}°C trên giao diện."
                else:
                    message = f"Đã cập nhật trên giao diện. {action}."
            elif self.config["mode"] == "simulation":
                message = f"Mô phỏng: {action}. Không gửi lệnh đến thiết bị thật."
            else:
                target = detail.get("requested_temperature")
                previous = detail.get("previous_temperature")
                if command.action in ("temperature", "adjust_temperature") and target is not None:
                    change = f"từ mức yêu cầu {previous:g}°C về {target:g}°C" if previous is not None else f"{target:g}°C"
                    message = f"ESP32 đã phát hồng ngoại: đặt nhiệt độ {change}, yêu cầu BẬT làm mát. "
                else:
                    message = f"ESP32 đã phát hồng ngoại: {action}. "
                message += "Kiểm tra tiếng bíp / phản hồi của điều hòa."
        return message, action, detail

    def setup(self, body):
        if self.config["mode"] != "hardware" and not self.demo:
            raise ValueError("Hãy kết nối ESP32 để thiết lập hồ sơ.")
        action = body.get("action")
        if action not in ("init", "setup_start", "remote_yes", "remote_no", "cancel_setup",
                          "learn_ready", "learn_retry", "learn_reposition", "learn_fans", "learn_skip", "learn_accept",
                          "learn_reject", "learn_save", "discover_save", "raw_config", "discover_ready", "discover_try", "discover_yes",
                          "discover_no", "discover_retry", "select", "import_funiki", "sync_on", "sync_off", "delete"):
            raise ValueError("Bước thiết lập không hợp lệ.")
        if self.room:
            self.room.manual_override('Bạn vừa thay đổi hồ sơ hoặc bước thiết lập')
        sequence = body.get("sequence")
        if type(sequence) is not int or not 0 <= sequence <= 0xffffffff:
            raise ValueError("Thiếu bước thiết lập hiện tại.")
        device = self.device()
        try:
            before = device.status()
        except DeviceTimeout:
            # Retry the read before validating the boot ID and sending any command.
            try:
                before = device.status()
            except DeviceTimeout as error:
                raise DeviceTimeout("ESP32 chưa trả trạng thái sau hai lần kiểm tra. Bước thiết lập chưa được gửi.") from error
        if before["boot_id"] != body.get("boot_id"):
            if self.demo:
                raise ValueError("Bản xem trước đã khởi động lại. Hãy tải trạng thái mới.")
            raise ValueError("ESP32 đã khởi động lại. Tải trạng thái mới.")
        fields = {"sequence": sequence}
        if action in ("setup_start", "select", "import_funiki", "raw_config", "delete"):
            slot = body.get("slot")
            if type(slot) is not int or not 0 <= slot < 8:
                raise ValueError("Chọn ô hồ sơ từ 0 đến 7.")
            fields["slot"] = slot
        if action == "delete":
            if body.get("confirm") is not True:
                raise ValueError("Bạn cần xác nhận xóa hồ sơ đã chọn.")
            if before.get("configuring"):
                raise ValueError("Dừng hoặc lưu phiên học trước khi xóa hồ sơ.")
            generation, name = body.get("generation"), body.get("name")
            if (type(generation) is not int or not 1 <= generation <= 0xffffffff or
                    not isinstance(name, str) or not name or len(name.encode()) > 47 or
                    any(ord(c) < 32 for c in name)):
                raise ValueError("Thông tin hồ sơ cần xóa không hợp lệ. Tải lại danh sách.")
            profiles = device.request("/api/profiles").get("profiles", [])
            if not any(row.get("slot") == slot and row.get("name") == name and
                       row.get("generation") == generation for row in profiles):
                raise ValueError("Hồ sơ đã thay đổi. Tải lại danh sách rồi chọn hồ sơ cần xóa.")
            fields.update(value=generation, name=name)
        if action == "raw_config":
            value = body.get("value")
            if type(value) is not int or not 20000 <= value <= 60000:
                raise ValueError("Nhập sóng mang từ 20000 đến 60000 Hz.")
            fields["value"] = value
        if action == "setup_start":
            start = body.get("start_temperature", 26)
            if type(start) is not int or not 17 <= start <= 28:
                raise ValueError("Nhiệt độ bắt đầu học từ 17 đến 28°C để còn hai bước tăng.")
            if "learning_start_temperature" not in before and start != 25:
                raise DeviceError("Thiết bị cần bản cập nhật hỗ trợ chọn nhiệt độ bắt đầu học.")
            fields["start_temperature"] = start
            for field, limit in (("selector", 31), ("name", 47)):
                value = body.get(field)
                if not isinstance(value, str) or not value.strip() or len(value.encode()) > limit or any(ord(c) < 32 for c in value):
                    raise ValueError("Tên máy hoặc mã hãng/model không hợp lệ.")
                fields[field] = value.strip()
        reply = device.multi_command(before, action, "setup-" + uuid.uuid4().hex, **fields)
        return {"result": reply, "status": self.status()}

    def virtual_press(self, body):
        if not self.demo:
            raise ValueError("Nút tạo mẫu tín hiệu chỉ có trong bản xem trước.")
        self.simulator.virtual_press(body)
        return self.status(body)



class Handler(BaseHTTPRequestHandler):
    server_version = "SmartRoom"
    sys_version = ""

    def log_message(self, *args):
        pass

    def respond(self, code, body, kind="application/json; charset=utf-8", *, filename=None, headers=None):
        if not isinstance(body, bytes):
            body = json.dumps(body, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", kind)
        if filename:
            self.send_header("Content-Disposition", f'attachment; filename="{filename}"')
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        for key, value in (headers or {}).items():
            self.send_header(key, value)
        ancestors = "'self'" if self.path.startswith("/people/") else "'none'"
        self.send_header("Content-Security-Policy", f"default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; frame-src 'self'; frame-ancestors {ancestors}; base-uri 'none'; form-action 'self'")
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass  # The browser may close an in-flight request during reload.

    def trusted_host(self):
        port = self.server.server_port
        return self.headers.get("Host") in {f"127.0.0.1:{port}", f"localhost:{port}", f"{self.server.server_address[0]}:{port}"}

    def require_host(self):
        if self.trusted_host():
            return True
        self.respond(403, {"message": "Host không hợp lệ."})
        return False

    def session_cookie(self, token, seconds):
        secure = "; Secure" if self.server.scheme == "https" else ""
        return (f"{self.server.cookie_name}={token}; Path=/; Max-Age={seconds}; "
                f"HttpOnly; SameSite=Strict{secure}")

    def session_token(self):
        cookies = SimpleCookie()
        try:
            cookies.load(self.headers.get("Cookie", ""))
        except CookieError:
            return ""
        session = cookies.get(self.server.cookie_name)
        return session.value if session else ""

    def require_session(self):
        if self.server.auth is None:
            self.session = None
            return True
        self.session = self.server.auth.session(self.session_token())
        if self.session is not None:
            return True
        if self.command == "GET" and self.path in ("/", "/people", "/people/"):
            self.respond(303, b"", headers={"Location": "/login"})
        else:
            self.respond(401, {"message": "Vui lòng đăng nhập Smart Room."})
        return False

    def session_data(self):
        if self.session is None:
            return {"token": self.server.token}
        return {"token": self.session.csrf, **self.session.public()}

    def auth_post(self, body):
        auth = self.server.auth
        if self.path == "/api/auth/setup":
            if not self.server.local_setup or auth.has_accounts():
                raise AuthError("Hãy đăng nhập hoặc khởi tạo quản trị trên máy chủ local.", 403)
            username, role = auth.create(body)
        elif self.path == "/api/auth/register":
            if not auth.has_accounts():
                raise AuthError("Mở Smart Room trên máy chủ để tạo tài khoản đầu tiên.", 403)
            username, role = auth.create(body, address=self.client_address[0])
        else:
            username, role = auth.login(body, self.client_address[0])
        auth.end(self.session_token())
        token, session = auth.start(username, role)
        return self.respond(200, session.public(),
                            headers={"Set-Cookie": self.session_cookie(token, SESSION_SECONDS)})

    def do_GET(self):
        if not self.require_host():
            return
        public = {"/login": ("login.html", "text/html; charset=utf-8"),
                  "/login.js": ("login.js", "text/javascript; charset=utf-8"),
                  "/login.css": ("login.css", "text/css; charset=utf-8")}
        if self.path == "/room-photo.webp":
            return self.respond(200, (ROOT / "web" / "room-photo.webp").read_bytes(), "image/webp")
        if self.path in public and self.server.auth is not None:
            name, kind = public[self.path]
            return self.respond(200, (ROOT / "web" / name).read_bytes(), kind)
        if self.path == "/api/auth/bootstrap" and self.server.auth is not None:
            try:
                return self.respond(200, {"setup": self.server.local_setup and not self.server.auth.has_accounts()})
            except sqlite3.Error:
                return self.respond(503, {"message": "Chưa đọc được kho tài khoản."})
        if not self.require_session():
            return
        if self.path == "/api/auth/audit" and self.session is not None:
            if self.session.role != "admin":
                return self.respond(403, {"message": "Cần quyền quản trị để xem nhật ký bảo mật."})
            try:
                return self.respond(200, {"events": self.server.auth.audit()})
            except sqlite3.Error:
                return self.respond(503, {"message": "Chưa đọc được nhật ký bảo mật."})
        if self.path.startswith("/api/people/"):
            path = "/api/" + self.path.removeprefix("/api/people/")
            if path == "/api/session":
                return self.respond(200, self.session_data())
            code, result = self.server.people.request(path)
            return self.respond(code, result)
        if self.path == "/people":
            self.send_response(302)
            self.send_header("Location", "/people/")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if self.path.startswith("/people/"):
            if self.path == "/people/api/session":
                return self.respond(200, self.session_data())
            if self.path.startswith("/people/api/"):
                code, result = self.server.people.request(self.path.removeprefix("/people"))
                return self.respond(code, result)
            files = {"/people/": ("index.html", "text/html; charset=utf-8"),
                     "/people/app.js": ("app.js", "text/javascript; charset=utf-8"),
                     "/people/style.css": ("style.css", "text/css; charset=utf-8")}
            if self.path not in files:
                return self.respond(404, {"error": "Không tìm thấy."})
            name, kind = files[self.path]
            return self.respond(200, (PEOPLE_ROOT / "web" / name).read_bytes(), kind)
        assets = {"/": ("index.html", "text/html; charset=utf-8"),
                  "/style.css": ("style.css", "text/css; charset=utf-8"),
                  "/app.js": ("app.js", "text/javascript; charset=utf-8"),
                  "/people-panel.js": ("people-panel.js", "text/javascript; charset=utf-8"),
                  "/room-panel.js": ("room-panel.js", "text/javascript; charset=utf-8")}
        if self.path in assets:
            name, kind = assets[self.path]
            return self.respond(200, (ROOT / "web" / name).read_bytes(), kind)
        if self.path == "/api/catalog":
            try:
                catalog = json.loads((ROOT.parent / "SmartIR_Multi_AC" / "catalog.json").read_text(encoding="utf-8"))
                return self.respond(200, {"entries": catalog["entries"]})
            except (OSError, ValueError, KeyError):
                return self.respond(200, {"entries": []})
        if self.path == "/api/session":
            return self.respond(200, self.session_data())
        if self.path == "/api/activity" or self.path.partition("?")[0] == "/api/passage-history":
            board_path = "/api/board/history"
            if self.path.partition("?")[0] == "/api/passage-history":
                query = parse_qs(urlsplit(self.path).query, keep_blank_values=True)
                mode = query.get("mode", ["doorway"])
                before = query.get("before", ["0"])
                if (set(query) - {"mode", "before"} or len(mode) != 1 or mode[0] not in ("doorway", "hand") or
                        len(before) != 1 or not before[0].isascii() or not before[0].isdecimal() or
                        len(before[0]) > 10 or int(before[0]) > 0xffffffff):
                    return self.respond(400, {"message": "Bộ lọc lịch sử lượt qua cửa không hợp lệ."})
                board_path = "/api/board/passages?" + urlencode({"mode": mode[0], "before": before[0]})
            controller = self.server.controller
            with controller.lock:
                device = controller.device() if controller.config["mode"] == "hardware" else None
            if device is None:
                return self.respond(200, {"ready": False})
            try:
                history = device.request(board_path)
            except DeviceError as error:
                if error.status_code in (404, 501):
                    return self.respond(200, {"ready": False})
                return self.respond(502, {"message": "Chưa đọc được lịch sử trên ESP32."})
            return self.respond(200, history)
        if self.path in ("/api/automation/history", "/api/automation/history.csv"):
            history = self.server.room.history
            try:
                if self.path.endswith(".csv"):
                    filename = "lich-su-auto-mo-phong.csv" if self.server.controller.demo else "lich-su-tu-dong-dieu-hoa.csv"
                    return self.respond(200, history.export_csv(), "text/csv; charset=utf-8",
                                        filename=filename)
                return self.respond(200, {"events": history.recent()})
            except (OSError, sqlite3.Error, ValueError):
                return self.respond(503, {"message": "Chưa đọc được lịch sử tự động. Kiểm tra thư mục data."})
        with self.server.controller.lock:
            if self.path == "/api/automation":
                return self.respond(200, self.server.controller.status()['automation'])
            if urlsplit(self.path).path == "/api/status":
                try:
                    params = parse_qs(urlsplit(self.path).query, keep_blank_values=True, max_num_fields=4)
                    expected = None
                    if params:
                        if (set(params) - {"boot_id", "phase", "sequence", "capture_sequence"} or
                                not {"boot_id", "phase", "sequence"} <= set(params) or
                                any(len(values) != 1 for values in params.values())):
                            raise ValueError("Thông tin bước học không hợp lệ.")
                        expected = {key: values[0] for key, values in params.items()}
                        if expected["phase"] not in LEARNING_STEPS or not 1 <= len(expected["boot_id"]) <= 64:
                            raise ValueError("Bước học không hợp lệ.")
                        for key in ("sequence", "capture_sequence"):
                            if key in expected:
                                expected[key] = int(expected[key])
                                if not 0 <= expected[key] <= 0xFFFFFFFF:
                                    raise ValueError("Mốc bước học không hợp lệ.")
                    return self.respond(200, self.server.controller.status(expected))
                except ValueError as error:
                    return self.respond(400, {"message": str(error)})
            if self.path == "/api/profiles":
                controller = self.server.controller
                current = controller.status()
                if not current["online"] or (current.get("firmware") != MULTI and not controller.demo):
                    return self.respond(200, {"profiles": []})
                try:
                    return self.respond(200, controller.device().request("/api/profiles"))
                except DeviceError as error:
                    return self.respond(502, {"message": str(error)})
            if self.path == "/api/log":
                if self.session is not None and self.session.role != "admin":
                    return self.respond(403, {"message": "Cần quyền quản trị để tải nhật ký chat."})
                return self.respond(200, list(self.server.controller.log))
        self.respond(404, {"message": "Không tìm thấy."})

    def do_POST(self):
        # Read the bounded request body before replying, including to rejected
        # requests. Closing a socket with unread bytes can reset the reply.
        timeout = self.connection.gettimeout()
        try:
            self.connection.settimeout(5)
            size = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(size) if 1 <= size <= 4096 else None
        except ValueError:
            raw = None
        except OSError:
            return
        finally:
            self.connection.settimeout(timeout)
        if not self.require_host():
            return
        auth = self.server.auth
        public_auth = auth is not None and self.path in ("/api/auth/setup", "/api/auth/login", "/api/auth/register")
        origin = self.headers.get("Origin")
        expected_origin = f"{self.server.scheme}://{self.headers.get('Host')}"
        if (auth is not None or origin) and origin != expected_origin:
            return self.respond(403, {"message": "Nguồn gửi yêu cầu không hợp lệ."})
        if auth is not None and self.headers.get_content_type() != "application/json":
            return self.respond(415, {"message": "Yêu cầu cần dùng định dạng JSON."})
        if not public_auth:
            if not self.require_session():
                return
            csrf = self.session.csrf if self.session is not None else self.server.token
            if not secrets.compare_digest(self.headers.get("X-Chat-Token", "").encode(), csrf.encode()):
                return self.respond(403, {"message": "Phiên không hợp lệ. Tải lại trang."})
            if self.session is not None and self.path != "/api/auth/logout":
                if self.session.role == "viewer":
                    return self.respond(403, {"message": "Tài khoản chỉ có quyền xem."})
                if self.path in ("/api/config", "/api/auth/accounts", "/api/auth/promote") and self.session.role != "admin":
                    return self.respond(403, {"message": "Thao tác này yêu cầu quyền quản trị."})
        try:
            if raw is None:
                raise ValueError("Yêu cầu quá lớn hoặc rỗng.")
            body = json.loads(raw)
            if not isinstance(body, dict):
                raise ValueError("Yêu cầu phải là JSON object.")
            if public_auth:
                return self.auth_post(body)
            if self.session is not None:
                if self.path == "/api/auth/logout":
                    auth.end(self.session_token())
                    auth.record(self.session.username, "Đăng xuất", "Thành công")
                    return self.respond(200, {"ok": True}, headers={"Set-Cookie": self.session_cookie("", 0)})
                if self.path == "/api/auth/accounts":
                    username, role = auth.create(body, actor=self.session.username)
                    return self.respond(201, {"username": username, "role": role})
                if self.path == "/api/auth/promote":
                    auth.promote(body.get("username"), self.session.username)
                    return self.respond(200, {"ok": True})
            if self.path.startswith("/api/people/"):
                path = "/api/" + self.path.removeprefix("/api/people/")
                code, result = self.server.people.request(path, body)
                return self.respond(code, result)
            if self.path.startswith("/people/api/"):
                code, result = self.server.people.request(self.path.removeprefix("/people"), body)
                return self.respond(code, result)
            with self.server.controller.lock:
                if self.path == "/api/chat":
                    reply = self.server.controller.chat(body.get("text"), body.get("id"), body.get("context"), body.get("press_context"), body.get("suggestion_token"))
                elif self.path == "/api/control":
                    reply = self.server.controller.manual_control(body)
                elif self.path == "/api/setup/check-press":
                    status = self.server.controller.status()
                    if not status["online"]:
                        raise DeviceError(status["message"])
                    reply = {"status": status, "result": check_remote_press(body, status)}
                elif self.path == "/api/setup":
                    reply = self.server.controller.setup(body)
                elif self.path == "/api/preview/press":
                    reply = self.server.controller.virtual_press(body)
                elif self.path == "/api/config":
                    reply = self.server.controller.configure(body)
                elif self.path == "/api/automation":
                    reply = self.server.room.configure(body)
                else:
                    return self.respond(404, {"message": "Không tìm thấy."})
            if self.session is not None:
                event = {"/api/config": "Cấu hình kết nối", "/api/setup": "Thiết lập hồ sơ",
                         "/api/automation": "Thiết lập AUTO"}.get(self.path)
                if self.path == "/api/chat":
                    event = "Chat: " + (reply.get("action") or "không nhận dạng")
                elif self.path == "/api/control":
                    event = reply["action"]
                if event:
                    auth.record(self.session.username, event, "Từ chối" if reply.get("ok") is False else "Đã xử lý")
            self.respond(200, reply)
        except AuthError as error:
            self.respond(error.status, {"message": str(error)})
        except sqlite3.Error:
            self.respond(503, {"message": "Chưa truy cập được kho dữ liệu Smart Room."})
        except (ValueError, TypeError, DeviceError) as error:
            self.respond(400, {"message": str(error)})
        except OSError:
            self.respond(500, {"message": "Không lưu được cấu hình. Kiểm tra quyền ghi thư mục data."})


class LocalHTTPServer(ThreadingHTTPServer):
    allow_reuse_port = False

    def server_bind(self):
        if os.name == "nt":
            self.allow_reuse_address = False
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()

    def get_request(self):
        connection, address = super().get_request()
        connection.settimeout(10)
        return connection, address

    def server_close(self):
        if getattr(self, "owns_backend", True):
            room = getattr(self, "room", None)
            if room is not None:
                room.close()
            people = getattr(self, "people", None)
            if people is not None and hasattr(people, "close"):
                people.close()
        super().server_close()


def make_server(port=8000, controller=None, bind="127.0.0.1", serial_port=None, *, auth=None, tls=None, shared=None):
    address = ipaddress.IPv4Address(bind)
    if not address.is_loopback:
        if not address.is_private or address.is_unspecified or address.is_multicast:
            raise ValueError("Chọn địa chỉ IPv4 của máy tính trong mạng nội bộ.")
        if auth is None or tls is None:
            raise ValueError("Mở web qua LAN cần kho tài khoản và chứng chỉ HTTPS.")
        if shared is None and not auth.has_accounts():
            raise ValueError("Mở web trên localhost để tạo tài khoản quản trị trước.")
    server = LocalHTTPServer((bind, port), Handler)
    server.owns_backend = shared is None
    try:
        if tls is not None:
            server.socket = tls.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
        server.scheme = "https" if tls is not None else "http"
        server.auth = auth
        server.local_setup = address.is_loopback
        server.cookie_name = f"smartroom_{server.server_port}"
        server.token = secrets.token_hex(24)
        if shared is None:
            server.controller = controller or Controller()
            server.people = (RoomDemo() if server.controller.demo else
                             PeopleService(None if serial_port else lambda: server.controller.config))
            server.room = RoomControl(server.controller, lambda: server.people.request('/api/status'))
            server.controller.room = server.room
        else:
            server.controller, server.people, server.room = shared.controller, shared.people, shared.room
    except Exception:
        server.server_close()
        raise
    return server


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, help="Mặc định 8000, hoặc 8003 ở chế độ demo")
    parser.add_argument("--serial-port", help="Dùng USB để thử cảm biến, ví dụ COM9")
    parser.add_argument("--lan-ip", help="IPv4 Wi-Fi của máy tính để mở qua HTTPS trên điện thoại")
    parser.add_argument("--local-port", type=int, help="Mở thêm localhost dùng chung bộ điều khiển với web LAN")
    parser.add_argument("--tls-cert", help="Tệp PEM có chứng chỉ HTTPS và chuỗi CA trung gian nếu có")
    parser.add_argument("--tls-key", help="Tệp PEM chứa khóa riêng HTTPS")
    parser.add_argument("--demo", action="store_true", help="Mô phỏng cả cảm biến, điều hòa và AUTO trong phiên riêng")
    parser.add_argument("--open-browser", action="store_true", help="Tự mở web sau khi khởi động")
    options = parser.parse_args()
    if options.local_port is not None and not options.lan_ip:
        parser.error("--local-port cần dùng cùng --lan-ip.")
    port = options.port if options.port is not None else (8003 if options.demo else 8000)
    if options.demo:
        if options.serial_port:
            parser.error("--demo sử dụng nguồn cảm biến mô phỏng.")
        with TemporaryDirectory(prefix="smart-room-demo-") as demo_dir:
            run_server(options, port, Controller(Path(demo_dir) / "config.json", demo=True))
        return
    # The established sensor environment contains numpy/scipy/sklearn/pyserial.
    # Reuse its interpreter when the user's ordinary Python lacks these packages.
    missing = any(importlib.util.find_spec(name) is None
                  for name in ("numpy", "scipy", "sklearn", "serial"))
    sensor_python = PEOPLE_ROOT / ".venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    if missing and sensor_python.exists() and Path(sys.executable).resolve() != sensor_python.resolve():
        os.execv(str(sensor_python), [str(sensor_python), "-X", "utf8", str(ROOT / "app.py"), *sys.argv[1:]])
    run_server(options, port)


def run_server(options, port, controller=None):
    server = lan_server = lan_thread = None
    try:
        tls = None
        if options.lan_ip or options.tls_cert or options.tls_key:
            if not options.tls_cert or not options.tls_key:
                raise ValueError("HTTPS cần --tls-cert và --tls-key.")
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.minimum_version = ssl.TLSVersion.TLSv1_2
            tls.load_cert_chain(options.tls_cert, options.tls_key)
        auth = WebAuth(ROOT / "data" / "web_auth.sqlite3")
        if options.local_port is None:
            server = make_server(port, controller=controller, bind=options.lan_ip or "127.0.0.1",
                                 serial_port=options.serial_port, auth=auth, tls=tls)
        else:
            server = make_server(options.local_port, controller=controller, serial_port=options.serial_port, auth=auth)
            lan_server = make_server(port, bind=options.lan_ip, auth=WebAuth(auth.path), tls=tls, shared=server)
    except (OSError, ValueError, sqlite3.Error) as error:
        if server is not None:
            server.server_close()
        raise SystemExit(f"Không mở được Smart Room: {error}") from None
    url = f"{server.scheme}://{server.server_address[0]}:{server.server_port}"
    pid_path = None if options.demo else ROOT / "data" / "server.pid"
    try:
        if pid_path is not None:
            pid_path.parent.mkdir(parents=True, exist_ok=True)
            pid_path.write_text(str(os.getpid()), encoding="ascii")
        print(f"Smart Room: {url}", flush=True)
        if options.demo:
            print("BAN XEM TRUOC - Cam bien, dieu hoa va AUTO dung du lieu gia lap.", flush=True)
        else:
            print("Che do dieu hoa: ESP32 that (Wi-Fi)." if server.controller.config["mode"] == "hardware"
                  else "Che do dieu hoa: Mo phong.", flush=True)
            try:
                sensors = server.people.get_app()
                if options.serial_port:
                    sensors.connect(options.serial_port, require_present=False)
                    print(f"Cảm biến phòng: tự kết nối {options.serial_port}. Xem trạng thái trong mục Đếm người.", flush=True)
            except ImportError:
                print("Thiếu thư viện đếm người trong môi trường Python.", file=sys.stderr, flush=True)
        if lan_server is not None:
            lan_thread = threading.Thread(target=lan_server.serve_forever, daemon=True)
            lan_thread.start()
            print(f"Smart Room qua Wi-Fi: https://{lan_server.server_address[0]}:{lan_server.server_port}", flush=True)
        if options.open_browser:
            webbrowser.open(url)
        print("Nhan Ctrl+C de dung may chu.", flush=True)
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if lan_thread is not None:
            lan_server.shutdown()
            lan_thread.join()
        if lan_server is not None:
            lan_server.server_close()
        server.server_close()
        if pid_path is not None and pid_path.exists() and pid_path.read_text(encoding="ascii") == str(os.getpid()):
            pid_path.unlink()


if __name__ == "__main__":
    main()
