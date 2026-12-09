"""Local occupancy policy and grounded room answers. No language model executes IR."""
from collections import deque
from datetime import datetime, timezone, timedelta
import json
import os
import re
import sqlite3
import threading
import time
import uuid

from commands import Command, CommandError, normalize, parse, request_text
from device import DeviceError, HttpDevice, MULTI
from automation_history import AutomationHistory
from people_service import room_occupancy, sensor_connected


DEFAULTS = {"small_max": 2, "medium_max": 4, "small_temp": 27,
            "medium_temp": 26, "large_temp": 25, "stable_seconds": 30,
            "cooldown_seconds": 180, "empty_seconds": 300, "empty_off": False}
DEMO_DEFAULTS = {**DEFAULTS, "small_max": 1, "stable_seconds": 2,
                 "cooldown_seconds": 3, "empty_seconds": 5, "empty_off": True}


def validate_policy(changes, base=None, *, demo=False, fast_temperature=False):
    if not isinstance(changes, dict) or set(changes) - set(DEFAULTS):
        raise ValueError("Quy tắc tự động không hợp lệ.")
    policy = {**(base or DEFAULTS), **changes}
    stable_min = 1 if demo else 5 if fast_temperature else 15
    for key, low, high in (("small_max", 1, 198), ("medium_max", 2, 199),
                           ("small_temp", 16, 30), ("medium_temp", 16, 30), ("large_temp", 16, 30),
                           ("stable_seconds", stable_min, 300),
                           ("cooldown_seconds", 1 if demo else 120, 1800),
                           ("empty_seconds", 1 if demo else 180, 3600)):
        if type(policy[key]) is not int or not low <= policy[key] <= high:
            raise ValueError(f"{key} phải là số nguyên từ {low} đến {high}.")
    if policy['small_max'] >= policy['medium_max']:
        raise ValueError("Ngưỡng nhóm đông phải lớn hơn ngưỡng nhóm ít người.")
    if type(policy['empty_off']) is not bool:
        raise ValueError("Chọn có hoặc không tắt khi phòng trống.")
    return policy


class RoomControl:
    def __init__(self, controller, people, clock=time.monotonic, start=True):
        self.controller, self.people, self.clock = controller, people, clock
        self.lock = threading.RLock()
        self.demo = getattr(controller, 'demo', False)
        self.policy = dict(DEMO_DEFAULTS if self.demo else DEFAULTS)
        self.policy_path = controller.config_path.with_name('automation.json')
        self.history = AutomationHistory(controller.config_path.with_name('automation_history.sqlite3'))
        self.history_warning = None
        try:
            if not self.demo and self.policy_path.exists():
                self.policy = validate_policy(json.loads(self.policy_path.read_text(encoding='utf-8')))
        except (OSError, ValueError, TypeError):
            pass
        self.enabled = False  # A restart always requires a deliberate new enable.
        self.board_url = None
        self.board_snapshot = None
        self.board_tx_observed = None
        self.binding = None
        self.candidate = None
        self.since = None
        self.last_sent = None
        self.sensor_boot = None
        self.reason = 'Đang tắt. Bạn có thể sửa quy tắc trước khi bật.'
        self.target = None
        self.count = None
        self.observation = None
        self.session = uuid.uuid4().hex
        self.sequence = 0
        self.events = deque(maxlen=40)
        self.stop = threading.Event()
        self.thread = None
        if start:
            self.thread = threading.Thread(target=self._run, daemon=True, name='room-policy')
            self.thread.start()

    def close(self):
        self.stop.set()
        if self.thread:
            self.thread.join(timeout=4)

    def event(self, kind, message, *, notify=True, once=False, **fields):
        self.sequence += 1
        event = {"id": f'{self.session}:{self.sequence}', "kind": kind, "message": message,
                 "time": datetime.now(timezone(timedelta(hours=7))).isoformat(timespec='seconds'),
                 "session": self.session, "mode": self.controller.config['mode'],
                 "enabled": self.enabled, **fields}
        if self.demo:
            event['source'] = 'simulation'
        try:
            if not self.history.append(event, once=once):
                return
        except (OSError, sqlite3.Error):
            self.history_warning = 'Một số mốc chưa được lưu. Kiểm tra quyền ghi và dung lượng thư mục data.'
        if not notify:
            return
        self.events.append(event)
        self.controller.log.append({"time": event['time'], "text": '[Tự động theo số người]',
                                    "ok": kind != 'error', "action": kind,
                                    "mode": self.controller.config['mode'], "message": message})

    def snapshot(self):
        with self.lock:
            return {"enabled": self.enabled, "policy": dict(self.policy), "reason": self.reason,
                    "target_temperature": self.target, "room_count": self.count,
                    "events": list(self.events), "source": 'simulation' if self.demo else 'room', "session": self.session,
                    "history_revision": self.sequence, "history_warning": self.history_warning}

    def _observe_board_adjustment(self, data, board):
        ui_event = data.get('event') or {}
        tx = data.get('tx') or {}
        state = data.get('state') or {}
        boot, sequence = data.get('boot_id'), tx.get('sequence')
        if (ui_event.get('code') != 'DOOR_AUTO_IR_SENT' or tx.get('completed') is not True or
                not isinstance(boot, str) or not boot or type(sequence) is not int or sequence <= 0):
            return
        key = (boot, sequence)
        if key == self.board_tx_observed:
            return
        self.board_tx_observed = key
        count = board.get('room_count')
        power_off = tx.get('power') is False
        self.event('adjustment', 'Web nhận được xác nhận ESP32 đã phát IR tự động.',
                   notify=False, once=True, id=f'esp32:{boot}:{sequence}', source='esp32',
                   enabled=board.get('enabled'), observed_count=count if type(count) is int and count >= 0 else None,
                   temperature=state.get('temperature') if not power_off else None,
                   command='power_off' if power_off else 'set_temperature', result='ir_sent',
                   tx_sequence=sequence)

    def status_snapshot(self, data):
        """When supported, display the ESP32's policy; the PC worker stays off."""
        with self.lock:
            url = self.controller.config.get('device_url')
            board = data.get('door_auto') if data is not None else None
            if isinstance(board, dict):
                self.enabled = False
                self.board_url, self.board_snapshot = url, board
                self._observe_board_adjustment(data, board)
                waited = board.get('wait_seconds', 0)
                return {**board, 'source': 'esp32', 'reachable': True,
                        'session': self.session, 'history_revision': self.sequence,
                        'history_warning': self.history_warning,
                        'room_count': None if board['room_count'] < 0 else board['room_count'],
                        'target_temperature': None if board['target_temperature'] < 0 else board['target_temperature'],
                        'reason': board['reason'] + (f' Còn {waited} giây.' if waited else '')}
            if data is None and self.controller.config['mode'] == 'hardware' and self.board_url == url and self.board_snapshot:
                return {**self.board_snapshot, 'source': 'esp32', 'reachable': False, 'enabled': None,
                        'session': self.session, 'history_revision': self.sequence,
                        'history_warning': self.history_warning,
                        'target_temperature': None, 'room_count': None,
                        'reason': 'Mất kết nối web với ESP32. Bo có thể vẫn chạy tự động; hãy kết nối lại để kiểm tra.'}
            if data is None and self.controller.config['mode'] == 'hardware' and not self.enabled:
                return {**self.snapshot(), 'reachable': False, 'enabled': None,
                        'reason': 'Chưa liên lạc được với ESP32 để xác nhận trạng thái tự động.'}
            self.board_url = self.board_snapshot = None
            return self.snapshot()

    def _binding(self, status):
        return (*self.controller.choice_target(status), (status.get('capabilities') or {}).get('generation'))

    def _check_device(self, status, policy):
        if not status.get('online'):
            raise ValueError('Cần kết nối bộ điều khiển trước khi bật tự động.')
        if status.get('configuring'):
            raise ValueError('Hoàn tất hoặc dừng học remote trước khi bật tự động.')
        if self.demo and (status.get('state') or {}).get('slot', -1) < 0:
            raise ValueError('Hãy học mã remote và chọn hồ sơ trước khi bật tự động.')
        hardware = self.controller.config['mode'] == 'hardware'
        if hardware or self.demo:
            if hardware and (status.get('firmware') != MULTI or (status.get('state') or {}).get('slot', -1) < 0):
                raise ValueError('Chọn hồ sơ SmartIR đã kiểm thử trước khi bật tự động.')
            if not isinstance(status.get('capabilities'), dict):
                raise ValueError('Chưa có khả năng điều khiển của hồ sơ để kiểm tra tự động.')
            for target in (policy['small_temp'], policy['medium_temp'], policy['large_temp']):
                HttpDevice.validate_control(status, Command('temperature', target))
            if policy['empty_off']:
                HttpDevice.validate_control(status, Command('power', False))

    def configure(self, body):
        """Caller holds controller.lock, shared with manual commands and worker."""
        if not isinstance(body, dict) or set(body) - {'policy', 'enabled'} or not body:
            raise ValueError('Cấu hình tự động không hợp lệ.')
        if 'enabled' in body and type(body['enabled']) is not bool:
            raise ValueError('Trạng thái tự động phải là bật hoặc tắt.')
        with self.lock:
            if self.controller.config['mode'] == 'hardware':
                device = self.controller.device()
                try:
                    status = device.status()
                except (DeviceError, ValueError):
                    if body.get('enabled') is False:
                        self.manual_override('Mất kết nối thiết bị')
                    raise
                else:
                    board = status.get('door_auto')
                    if isinstance(board, dict):
                        self.status_snapshot(status)
                        payload = {'boot_id': status['boot_id']}
                        if 'enabled' in body or board.get('occupancy_priority') is not True:
                            payload['enabled'] = str(body.get('enabled', board['enabled'])).lower()
                        if 'policy' in body:
                            policy = validate_policy(body['policy'], board['policy'],
                                                     fast_temperature=bool(board.get('temperature_cooldown_seconds')))
                            payload.update({key: str(value).lower() for key, value in policy.items()})
                        result = device.request('/api/door-auto', payload, form=True)
                        if result['enabled'] != board['enabled'] or 'policy' in body:
                            self.event('policy', 'Đã lưu thiết lập AUTO trên ESP32.',
                                       notify=False, source='esp32', enabled=result['enabled'],
                                       policy=result['policy'], result='enabled' if result['enabled'] else 'disabled')
                        return self.status_snapshot({'door_auto': result})
            policy = validate_policy(body.get('policy', {}), self.policy, demo=self.demo)
            enable = body.get('enabled', self.enabled)
            status = self.controller.status() if enable else None
            if enable:
                self._check_device(status, policy)
            if 'policy' in body:
                self.policy_path.parent.mkdir(parents=True, exist_ok=True)
                tmp = self.policy_path.with_suffix('.tmp')
                tmp.write_text(json.dumps(policy, ensure_ascii=False, indent=2), encoding='utf-8')
                os.replace(tmp, self.policy_path)
            was_enabled = self.enabled
            self.policy = policy
            self.enabled = enable
            self.binding = self._binding(status) if enable else None
            self.candidate, self.since, self.target = None, None, None
            self.count = self.observation = None
            self.sensor_boot = None
            self.reason = 'Đang chờ bộ đếm qua cửa và radar xác nhận.' if enable else 'Đã tắt tự động.'
            if was_enabled != enable or 'policy' in body:
                self.event('policy', 'Đã bật tự động theo số người. ' + self.reason if enable else
                           'Đã lưu quy tắc; tự động đang tắt.' if 'policy' in body else 'Đã tắt tự động theo số người.',
                           policy=dict(policy), result='enabled' if enable else 'disabled')
            return self.snapshot()

    def manual_override(self, reason='Bạn vừa điều khiển thủ công'):
        with self.lock:
            if self.enabled:
                self.enabled = False
                self.candidate, self.since, self.target = None, None, None
                self.count = self.observation = None
                self.reason = reason + '; tự động đã tắt. Bật lại khi muốn tiếp tục.'
                self.event('manual', self.reason, result='disabled')

    def _wait(self, message, edge):
        self.candidate, self.since, self.target, self.count = None, None, None, None
        self.observation = None
        if self.reason != message:
            self.reason = message
            self.event('waiting', message, result='holding', quality=edge.get('quality'),
                       room_issue=edge.get('room_issue'))

    @staticmethod
    def _sensor_key(state):
        edge, radar = state.get('edge') or {}, state.get('radar') or {}
        return ((edge.get('frame') or {}).get('boot_id'), edge.get('room_revision'),
                radar.get('session'), radar.get('revision'))

    def tick(self):
        """One deterministic evaluation; production caller holds controller.lock."""
        with self.lock:
            if not self.enabled:
                return
            code, state = self.people()
            edge = state.get('edge') or {}
            if code != 200:
                return self._wait('Chưa đọc được cảm biến. Giữ nguyên điều hòa.', edge)
            sensor_key = self._sensor_key(state)
            if sensor_connected(state) and edge.get('quality') == 'good' and sensor_key[0]:
                if self.sensor_boot is not None and self.sensor_boot != sensor_key[0]:
                    return self.manual_override('Cảm biến vừa khởi động lại')
                self.sensor_boot = sensor_key[0]
            occupancy = room_occupancy(state)
            count = occupancy['count']
            if count is None:
                return self._wait(occupancy['message'] + ' Giữ nguyên điều hòa.', edge)
            now, policy = self.clock(), self.policy
            target = None if count == 0 else policy['small_temp'] if count <= policy['small_max'] else (
                policy['medium_temp'] if count <= policy['medium_max'] else policy['large_temp'])
            self.count, self.target = count, target
            entered, exited = edge.get('entered'), edge.get('exited')
            observation = (count, entered, exited, edge.get('room_revision'))
            if self.observation != observation:
                self.observation = observation
                self.event('occupancy', 'Số người qua cửa phù hợp với trạng thái hiện diện từ radar.', notify=False,
                           count=count, entered=entered, exited=exited, temperature=target,
                           quality=edge['quality'], result='observed')
            candidate = (sensor_key, target) if count else (sensor_key, 'empty', entered, exited)
            if candidate != self.candidate:
                self.candidate, self.since = candidate, now
            delay = policy['empty_seconds'] if count == 0 else policy['stable_seconds']
            elapsed = now - self.since
            if count == 0 and not policy['empty_off']:
                self.reason = 'Phòng đang trống; quy tắc hiện tại giữ nguyên điều hòa.'
                return
            if elapsed < delay:
                observed = f'Ước lượng {count} người' if count else 'Hai cảm biến báo phòng trống'
                self.reason = f'{observed}. Chờ thêm {max(1, int(delay - elapsed))} giây.'
                return
            if self.last_sent is not None and now - self.last_sent < policy['cooldown_seconds']:
                self.reason = 'Đang giãn thời gian giữa hai lệnh tự động; giữ nguyên điều hòa.'
                return
            status = self.controller.status()
            if isinstance(status.get('door_auto'), dict):
                self.enabled = False
                return
            if self._binding(status) != self.binding or not status.get('online') or status.get('configuring'):
                return self.manual_override('Bộ điều khiển, hồ sơ hoặc phiên thiết lập đã thay đổi')
            actual = status.get('state') or {}
            if (count == 0 and actual.get('power') is False) or (count > 0 and actual.get('power') is True and actual.get('temperature') == target):
                self.reason = f'Đã yêu cầu {target}°C; không phát lại lệnh.' if count else 'Máy đã được yêu cầu tắt; không phát lại.'
                return
            def readings_unchanged():
                # This also runs after HttpDevice's final profile check.
                latest_code, latest = self.people()
                latest_edge = latest.get('edge') or {}
                if (latest_code == 200 and room_occupancy(latest)['count'] == count and
                        self._sensor_key(latest) == sensor_key and
                        (latest_edge.get('entered'), latest_edge.get('exited')) == (entered, exited)):
                    return True
                self._wait('Dữ liệu cảm biến vừa thay đổi. Giữ nguyên điều hòa để kiểm tra lại.', latest_edge)
                return False

            command = Command('power', False) if count == 0 else Command('temperature', target)
            request_id = 'room-' + uuid.uuid4().hex
            previous = actual.get('temperature')
            fields = {
                'count': count, 'entered': entered, 'exited': exited, 'temperature': target,
                'previous_temperature': previous if type(previous) in (int, float) else None,
                'quality': edge['quality'], 'stable_for_seconds': round(elapsed, 1),
                'command': 'power_off' if count == 0 else 'set_temperature', 'request_id': request_id,
            }
            try:
                # A failed/uncertain send is never retried by this policy.
                device = self.controller.device()
                if self.controller.config['mode'] == 'hardware':
                    result = device.execute(command, request_id, expected_target=self.binding[2:],
                                            before_send=readings_unchanged)
                    if result.get('status') == 'held':
                        return
                else:
                    if not readings_unchanged():
                        return
                    result = device.execute(command, request_id)
                if result.get('status') != 'sent' or (self.controller.config['mode'] == 'hardware' and result.get('ir_sent') is not True):
                    raise DeviceError('Chưa xác nhận được kết quả phát lệnh.')
            except (DeviceError, ValueError, OSError) as error:
                self.enabled = False
                self.reason = f'Tự động đã dừng: {error} Kiểm tra máy rồi chủ động bật lại; không tự gửi lại lệnh.'
                self.event('error', self.reason, result='unconfirmed', **fields)
                return
            self.last_sent = self.clock()
            mode = 'Mô phỏng' if self.controller.config['mode'] == 'simulation' else 'ESP32 xác nhận đã phát IR'
            decision = f'{count} người, nhóm số đếm ổn định {delay} giây → yêu cầu làm mát {target}°C' if count else f'Phòng trống {delay} giây → yêu cầu tắt máy'
            self.reason = decision + '.'
            self.event('adjustment', f'{decision} trên giao diện.' if self.demo else
                       f'{decision}. {mode}; trạng thái là lệnh yêu cầu, chưa có phản hồi vật lý từ điều hòa.',
                       result='simulated' if self.controller.config['mode'] == 'simulation' else 'ir_sent', **fields)

    def _run(self):
        while not self.stop.wait(1):
            if not self.enabled:
                continue
            with self.controller.lock:
                if self.stop.is_set():
                    return
                try:
                    self.tick()
                except Exception:
                    # The worker must fail closed, including unexpected data shapes.
                    with self.lock:
                        self.enabled = False
                        self.reason = 'Tự động đã dừng do dữ liệu không hợp lệ. Kiểm tra hệ thống rồi bật lại.'
                        self.event('error', self.reason)

    def policy_text(self, p=None, board=False, temperature_cooldown=None):
        p = p or self.policy
        empty = 'A/B và radar cùng báo trống' if board else 'Hai cảm biến cùng báo trống'
        timing = (f"Chờ số đếm ổn định {p['stable_seconds']} giây, cách hai lệnh đổi nhiệt ít nhất "
                  f"{temperature_cooldown} giây khi máy đang chạy. "
                  f"Lệnh bật/tắt chờ {p['cooldown_seconds']} giây từ lần phát IR trước. "
                  if temperature_cooldown else
                  f"Chờ nhóm số đếm ổn định {p['stable_seconds']} giây, cách hai lệnh ít nhất {p['cooldown_seconds']} giây. ")
        return (f"1–{p['small_max']} người → {p['small_temp']}°C; "
                f"{p['small_max'] + 1}–{p['medium_max']} người → {p['medium_temp']}°C; "
                f"từ {p['medium_max'] + 1} người → {p['large_temp']}°C. "
                + timing
                + (f"{empty} {p['empty_seconds']} giây thì tắt. " if p['empty_off'] else 'Phòng trống: giữ nguyên điều hòa. ')
                + 'Có thể sửa mức nhiệt theo phòng và mức thoải mái.')

    def reply(self, text):
        if not isinstance(text, str) or not 1 <= len(text) <= 300:
            return None
        s = request_text(normalize(text))
        # "Quạt điều hòa tự động" is fan Auto, not the occupancy policy.
        if re.search(r'\bquat\b', s):
            try:
                if parse(text).action == 'fan':
                    return None
            except CommandError:
                pass
        if s in {'bat tu dong theo so nguoi', 'bat dieu khien tu dong theo so nguoi'}:
            auto = self.configure({'enabled': True})
            note = self.policy_text(auto['policy'], auto['source'] == 'esp32', auto.get('temperature_cooldown_seconds'))
            return 'Đã bật tự động theo số người. ' + note + '\n' + auto['reason'], 'room_auto', None
        if s in {'tat tu dong theo so nguoi', 'dung tu dong theo so nguoi'}:
            self.configure({'enabled': False})
            return 'Đã tắt tự động theo số người. Bạn điều khiển bằng chat như bình thường.', 'room_auto', None
        if re.search(r'\b(tu dong|tu dieu chinh|quy tac)\b', s) and re.search(r'\b(nguoi|dieu hoa|may lanh|dem|quy tac)\b', s):
            auto = self.controller.status().get('automation') if self.controller.config['mode'] == 'hardware' else None
            auto = auto or self.snapshot()
            prefix = 'Chưa đọc được trạng thái tự động. ' if auto['enabled'] is None else ('Tự động đang bật. ' if auto['enabled'] else 'Tự động đang tắt. ')
            policy = self.policy_text(auto['policy'], auto['source'] == 'esp32', auto.get('temperature_cooldown_seconds'))
            return (prefix + policy + '\n' + auto['reason'],
                    'room_policy', None)
        if not re.search(r'\b(dem nguoi|bao nhieu nguoi|may nguoi|so nguoi|co nguoi|con nguoi|phong trong|sr05|srf05|vl53l8cx|ld2410c|radar|cam bien|thuat toan dem)\b', s):
            return None
        code, data = self.people()
        if self.demo and (code != 200 or not sensor_connected(data)):
            answer = 'Luồng dữ liệu đang tạm ngắt. Mở tab Đếm người để khôi phục.'
        elif code != 200 or not sensor_connected(data):
            answer = 'Chưa có kết nối cảm biến. Mở tab Đếm người để kiểm tra ESP32-S3. Chưa thể xác nhận số người trong phòng.'
        else:
            edge = data.get('edge') or {}
            sr05 = (data.get('sensor') or {}).get('model') == 'sr05'
            sensor_name = 'cặp SR05' if sr05 else 'VL53L8CX'
            occupancy = room_occupancy(data)
            radar = data.get('radar') or {}
            board = self.board_snapshot is not None and self.board_url == self.controller.config.get('device_url')
            if occupancy['reason'] == 'conflict':
                answer = occupancy['message'] + ' AUTO giữ nguyên điều hòa.'
            elif board and data.get('sensor', {}).get('ready') and edge.get('quality') == 'good' and edge.get('room_valid'):
                answer = (f"Bộ đếm qua cửa đang ước lượng {edge['room_count']} người trong phòng, "
                          f"{edge.get('entered', 0)} lượt vào và {edge.get('exited', 0)} lượt ra. "
                          'AUTO trên ESP32 dùng số đếm này khi cửa đã trống và số đếm ổn định.')
            elif occupancy['count'] is None and occupancy['presence'] == 'occupied':
                answer = 'LD2410C phát hiện có người. Chưa xác nhận được số người để dùng cho AUTO. ' + occupancy['message']
            elif data.get('sensor', {}).get('ready') is False or edge.get('quality') in {'stale', 'disconnected'}:
                answer = f'Chưa có khung đo mới từ {sensor_name}; số người hiện chưa xác định, không được xem là 0. Kiểm tra trạng thái trong tab Đếm người.'
            elif edge.get('quality') == 'uncalibrated':
                source = 'Hai SR05' if sr05 else sensor_name
                answer = f'{source} đang đo nhưng chưa lấy nền. Để cửa trống rồi bấm Lấy nền trống trong tab Đếm người.'
            elif edge.get('quality') != 'good':
                answer = 'Dữ liệu đếm hiện chưa đủ tốt để kết luận số người. ' + str(edge.get('message', 'Kiểm tra tab Đếm người.'))
            elif edge.get('room_valid') and type(edge.get('room_count')) is int:
                answer = (f"Bộ đếm qua cửa đang ước lượng {edge['room_count']} người trong phòng, "
                          f"{edge.get('entered', 0)} lượt vào và {edge.get('exited', 0)} lượt ra từ lần khởi tạo. ")
                if edge.get('baseline_optional') and occupancy['reason'] == 'ready' and occupancy['count']:
                    answer += 'Số người được tính từ hai cảm biến A/B.'
                elif occupancy['reason'] == 'ready':
                    answer += 'Radar xác nhận có người.' if occupancy['count'] else 'Radar cũng báo phòng trống.'
                else:
                    answer += occupancy['message']
            elif sr05:
                answer = 'Chờ A và B cùng trống rồi xác nhận số người đang có trong phòng ở tab Đếm người.'
            else:
                count = edge.get('in_view_count')
                answer = (f"Đang theo dõi {count} cụm trong vùng nhìn. " if type(count) is int else 'Chưa có số cụm ổn định. ')
                answer += 'Số cụm chưa phải tổng người trong phòng. Để dùng tự động theo số người, cấu hình đếm qua cửa và xác nhận số người ban đầu trong tab Đếm người.'
            if 'thuat toan' in s:
                answer += ('\nThuật toán đọc hai SR05: A → B tính vào, B → A tính ra. ' if sr05 else
                           '\nThuật toán dùng VL53L8CX lấy nền, gom cụm và theo dõi quỹ đạo qua cửa để cộng/trừ lượt. ')
                answer += ('LD2410C xác nhận hiện diện, kể cả người ngồi yên có vi chuyển động. ' +
                           ('AUTO trên ESP32 dùng dữ liệu mới và số đếm hợp lệ từ cửa.' if board else
                            'AUTO của web cần cả hai cảm biến có dữ liệu mới và cùng kết luận về hiện diện.'))
            elif re.search(r'\b(radar|ld2410c)\b', s) and occupancy['reason'] != 'conflict':
                radar_label = {'occupied': 'có người', 'clear': 'chưa thấy người',
                               'settling': 'đang xác nhận'}.get(radar.get('status'), 'chưa có tín hiệu hợp lệ')
                answer += f' Radar LD2410C: {radar_label}.'
        return answer, 'people_status', None
