"""Run the room sensors and doorway algorithm inside the AC Chat web server."""
from functools import lru_cache
from pathlib import Path
import sys
import threading

from device import HttpDevice

PEOPLE_ROOT = Path(__file__).resolve().parent.parent / "People_Count_Local"


def sensor_connected(state):
    return state.get('connected', state.get('usb_connected', False))


def room_occupancy(state):
    """Combine a doorway estimate with radar presence from the same ESP32 boot."""
    edge = state.get('edge') or {}
    radar = state.get('radar') or {}
    boot = (edge.get('frame') or {}).get('boot_id')
    radar_status = radar.get('status')
    connected = sensor_connected(state)
    uses_ab_count = edge.get('baseline_optional') is True
    occupied = connected and radar_status == 'occupied'
    count = edge.get('room_count')
    result = {'count': None, 'presence': 'occupied' if occupied and not uses_ab_count else 'unknown'}

    if not connected:
        reason = 'connection'
        message = ('Luồng dữ liệu đang tạm ngắt.' if state.get('simulated') else
                   'Chưa nhận được dữ liệu cảm biến từ ESP32-S3.')
    elif edge.get('hand_test') is True:
        return {'count': None, 'presence': 'unknown', 'reason': 'hand_test',
                'message': 'Đang thử bộ đếm A/B bằng tay. Radar báo hiện diện riêng.'}
    elif (state.get('sensor') or {}).get('ready') is False or edge.get('quality') != 'good':
        reason, message = 'tof', 'Cần dữ liệu mới và hợp lệ từ bộ đếm qua cửa.'
    elif not edge.get('room_valid') or (edge.get('config') or {}).get('mode') != 'doorway':
        reason, message = 'count', 'Cần xác nhận số người ban đầu khi cửa trống.'
    elif type(count) is not int or not 0 <= count <= 200 or not boot:
        reason, message = 'count', 'Số người trong phòng chưa hợp lệ.'
    elif edge.get('doorway_pending'):
        reason, message = 'crossing', 'Đang xác nhận lượt qua cửa.'
    elif uses_ab_count and count > 0:
        return {'count': count, 'presence': 'occupied', 'reason': 'ready',
                'message': f'Đang dùng số đếm A/B ({count} người).'}
    elif uses_ab_count and count == 0 and edge.get('gate_clear') is not True:
        reason, message = 'crossing', 'Chờ vùng cửa trống để xác nhận phòng trống.'
    elif (uses_ab_count and radar.get('boot_id') == boot and
          (occupied or (radar_status == 'settling' and radar.get('target') in (1, 2, 3)))):
        return {'count': None, 'presence': 'occupied', 'reason': 'conflict',
                'message': 'A/B báo 0 nhưng radar thấy người. Kiểm tra lại số người trong phòng.'}
    elif radar_status == 'settling' and radar.get('boot_id') == boot:
        reason, message = 'radar_settling', 'Radar đang xác nhận trạng thái hiện diện.'
    elif radar_status not in ('occupied', 'clear') or radar.get('boot_id') != boot:
        reason, message = 'radar', 'Chưa có tín hiệu LD2410C hợp lệ. Kiểm tra nguồn 5 V, GND và TX → GPIO1.'
    elif count == 0 and occupied:
        reason, message = 'conflict', 'Bộ đếm về 0 nhưng radar vẫn thấy người. Kiểm tra số người thực tế.'
    elif count > 0 and not occupied:
        reason, message = 'conflict', f'Bộ đếm ước lượng {count} người nhưng radar báo trống. Kiểm tra vùng phủ và số người thực tế.'
    elif count == 0 and edge.get('gate_clear') is not True:
        reason, message = 'crossing', 'Chờ vùng cửa trống để xác nhận phòng trống.'
    else:
        return {'count': count, 'presence': 'occupied' if count else 'empty', 'reason': 'ready',
                'message': f'Đếm qua cửa ước lượng {count} người, phù hợp với radar.' if count
                else 'Bộ đếm và radar cùng báo phòng trống.'}
    return {**result, 'reason': reason, 'message': message}


class PeopleService:
    def __init__(self, get_config=None):
        self.app = None
        self.lock = threading.Lock()
        self.get_config = get_config
        self.network_device = lru_cache(maxsize=1)(self._network_device)

    @staticmethod
    def _network_device(url, key):
        try:
            return HttpDevice(url, key, timeout=0.5)
        except ValueError:
            return None

    def lan_device(self):
        config = self.get_config()
        if config["mode"] == "hardware" and config["device_url"] and config["api_key"]:
            return self.network_device(config["device_url"], config["api_key"])
        return None

    def get_app(self):
        with self.lock:
            if self.app is None:
                workspace = str(PEOPLE_ROOT.parent)
                if workspace not in sys.path:
                    sys.path.insert(0, workspace)
                from People_Count_Local.people_server import PeopleApp
                self.app = PeopleApp(self.lan_device if self.get_config else None)
            return self.app

    def snapshot(self):
        """Read the latest state produced by the background sensor reader."""
        state = self.get_app().snapshot()
        return {**state, 'occupancy': room_occupancy(state)}

    def setup_on_device(self, path, body, app):
        with app.lock:
            target = self.lan_device()
            if app.port is not None or target is None:
                return None
            if app.lan_target is not target or not app.snapshot()['connected']:
                raise ValueError('Cần kết nối Wi-Fi với ESP32-S3 để chỉnh bộ đếm.')
            if app.lan_edge is None:
                return None
            values = {}
            if path == '/api/hand-test':
                if app.sensor.get('model') != 'sr05' or not isinstance(app.lan_edge.get('hand_test'), bool):
                    raise ValueError('ESP32 này chưa hỗ trợ thử A/B trên bàn.')
                action = 'hand_test'
                values['mode'] = 'on' if body['enabled'] else 'off'
            elif path == '/api/calibrate':
                if body.get('empty_confirmed') is not True:
                    raise ValueError('Cần xác nhận cảm biến cố định và vùng nhìn trống.')
                action = 'calibrate'
                values['mode'] = 'guided' if body.get('doorway_setup') is True else 'keep'
            elif path == '/api/direction':
                if body not in ({'action': 'start'}, {'action': 'apply'}):
                    raise ValueError('Chọn bắt đầu hoặc dùng chiều đã đo.')
                action = 'direction_' + body['action']
            elif path == '/api/configure':
                if ('mode' in body and body['mode'] not in ('view', 'doorway') or
                        'axis' in body and body['axis'] not in ('row', 'col') or
                        'entry_low_to_high' in body and type(body['entry_low_to_high']) is not bool):
                    raise ValueError('Chế độ, trục hoặc chiều qua cửa không hợp lệ.')
                action = 'configure'
                values = dict(body)
                if 'entry_low_to_high' in values:
                    values['entry_low_to_high'] = 'true' if values['entry_low_to_high'] else 'false'
            else:
                if body['confirmed'] is not True or type(body['number']) is not int or not 0 <= body['number'] <= 200:
                    raise ValueError('Cần xác nhận số người thực tế từ 0 đến 200.')
                action = 'initialize'
                values['number'] = body['number']

            # Ignore any poll begun before this mutation. Until the next poll,
            # an uncertain HTTP result must not feed the automation policy.
            app.generation += 1
            app.connected = False
            result = target.people_setup(action, **values)
            if result.get('ok') is not True:
                raise ValueError('ESP32 chưa xác nhận lệnh thiết lập bộ đếm.')
            return result

    def request(self, path, body=None):
        allowed = {"/api/status", "/api/ports"} if body is None else {
            "/api/connect", "/api/disconnect", "/api/calibrate",
            "/api/direction", "/api/configure", "/api/initialize", "/api/hand-test"}
        if path not in allowed:
            return 404, {"error": "Không tìm thấy."}
        try:
            if body is not None and not isinstance(body, dict):
                raise ValueError("Yêu cầu cảm biến phải là JSON object.")
            if path == "/api/hand-test" and (set(body) != {"enabled"} or type(body["enabled"]) is not bool):
                raise ValueError("Chọn bật hoặc tắt chế độ thử trên bàn.")
            if path == "/api/configure":
                if not body or set(body) - {"mode", "axis", "entry_low_to_high"}:
                    raise ValueError("Chỉ được chọn chế độ đếm, trục và hướng đi vào.")
            if path == "/api/initialize" and set(body) != {"number", "confirmed"}:
                raise ValueError("Cần số người ban đầu và xác nhận đã đối chiếu thực tế.")
            if path == "/api/status":
                return 200, self.snapshot()
            app = self.get_app()
            if path == "/api/ports":
                from serial.tools import list_ports
                return 200, [{"port": p.device, "description": p.description}
                             for p in list_ports.comports()]
            if self.get_config and path in ('/api/calibrate', '/api/direction', '/api/configure', '/api/initialize', '/api/hand-test'):
                result = self.setup_on_device(path, body, app)
                if result is not None:
                    return 200, result
            if path == '/api/hand-test':
                raise ValueError('Kết nối ESP32-S3 qua Wi-Fi trước khi thử A/B trên bàn.')
            if path == "/api/connect":
                app.connect(body.get("port"))
            elif path == "/api/disconnect":
                app.disconnect()
            elif path == "/api/calibrate":
                with app.lock:
                    app.engine.calibration_start(body.get("empty_confirmed"))
                    if body.get("doorway_setup") is True:
                        app.engine.configure({"mode": "view", "min_area": 3})
            elif path == "/api/direction":
                with app.lock:
                    if body == {"action": "start"}:
                        app.engine.start_direction_trial()
                    elif body == {"action": "apply"}:
                        return 200, {"ok": True, "direction": app.engine.apply_direction_trial()}
                    else:
                        raise ValueError("Chọn bắt đầu hoặc dùng chiều đã đo.")
            elif path == "/api/configure":
                with app.lock:
                    app.engine.configure(body)
            elif path == "/api/initialize":
                with app.lock:
                    state = app.snapshot()
                    if (state.get("connected") is False or (state.get("sensor") or {}).get("ready") is False
                            or state["edge"].get("quality") != "good"):
                        raise ValueError("Cần dữ liệu cảm biến mới và ổn định trước khi xác nhận số người trong phòng.")
                    app.engine.initialize_room(body.get("number"), body.get("confirmed"))
            return 200, {"ok": True}
        except ImportError:
            return 503, {"error": "Chưa tải được phần đếm người. Khởi động web bằng CHAY_CHATBOT.cmd để dùng môi trường đã cài thư viện."}
        except (ValueError, TypeError, RuntimeError) as error:
            return 400, {"error": str(error)}

    def close(self):
        with self.lock:
            if self.app is not None:
                self.app.close()
                self.app = None
