"""Interactive SR05 and radar fixtures for the offline Smart Room demo."""
from collections import deque
from math import ceil
import threading
import time

from people_service import room_occupancy


class RoomDemo:
    PASSAGES = {'in': ('a', 'ab', 'b'), 'out': ('b', 'ab', 'a'), 'turn': ('a', 'a')}
    STEP_SECONDS = 0.55
    CALIBRATION_SECONDS = 2
    ENTRY_DELAY_SECONDS = 3
    EXIT_DELAY_SECONDS = 60
    HIGHLIGHT_SECONDS = 2

    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.lock = threading.Lock()
        self.frame_origin = self.clock()
        self.frames_before_pause = 0
        self.failures_before_resume = 0
        self.paused_at = None
        self.calibration = None
        self.passage = None
        self.next_passages = deque()
        self.last_passage = None
        self.count = 0
        self.entered = self.exited = self.revision = 0
        self.events = deque(maxlen=5)

    def record(self, kind, age=0):
        self.events.append({'kind': kind, 'count': self.count, 'time': time.time() - age})

    def initialize(self, number, age=0):
        self.count, self.entered, self.exited = number, 0, 0
        self.revision += 1
        self.last_passage = None
        self.events.clear()
        self.record('initialize', age)

    def advance(self, now):
        if self.calibration is not None:
            start, number = self.calibration
            end = start + self.CALIBRATION_SECONDS
            if now >= end:
                self.calibration = None
                if number is not None:
                    self.initialize(number, now - end)
                    entry = end + self.ENTRY_DELAY_SECONDS
                    exit_at = entry + len(self.PASSAGES['in']) * self.STEP_SECONDS + self.EXIT_DELAY_SECONDS
                    self.next_passages.extend((('in', entry), ('out', exit_at)))

        while self.passage or self.next_passages:
            if self.passage is None:
                if now < self.next_passages[0][1]:
                    break
                self.passage = self.next_passages.popleft()
            kind, start = self.passage
            steps = self.PASSAGES[kind]
            end = start + len(steps) * self.STEP_SECONDS
            if now < end:
                index = min(int((now - start) / self.STEP_SECONDS), len(steps) - 1)
                return steps[index]
            self.passage = None
            self.last_passage = (kind, end)
            if kind == 'in':
                self.entered += 1
                self.count += 1
            elif kind == 'out':
                self.exited += 1
                self.count -= 1
            self.record(kind, now - end)
        return ''

    def snapshot(self, now, blocked):
        connected = self.paused_at is None
        frame_elapsed = (now if connected else self.paused_at) - self.frame_origin
        seq = self.frames_before_pause + int(frame_elapsed * 10) + 1
        failures = self.failures_before_resume + (0 if connected else int((now - self.paused_at) * 2) + 1)
        calibrating = self.calibration is not None
        frame = {'type': 'sr05_frame', 'boot_id': 'room-demo', 'seq': seq,
                 'a_mm': 380 if 'a' in blocked else 850, 'b_mm': 420 if 'b' in blocked else 870}
        edge = {'frame': frame if connected else None, 'fps': 10,
                'quality': ('calibrating' if calibrating else 'good') if connected else 'disconnected',
                'background_zones': 0 if calibrating else 2, 'valid_zones': 2 if connected else 0,
                'config': {'mode': 'doorway', 'axis': 'col', 'entry_low_to_high': True},
                'gate_clear': not blocked, 'blocked_a': 'a' in blocked, 'blocked_b': 'b' in blocked,
                'doorway_pending': bool(blocked), 'room_valid': connected and self.count is not None,
                'room_count': self.count if connected else None, 'room_revision': self.revision,
                'entered': self.entered, 'exited': self.exited, 'events': list(self.events)}
        if calibrating:
            edge.update(calibration_frames=int((now - self.calibration[0]) * 10),
                        calibration_target=self.CALIBRATION_SECONDS * 10)
        if self.passage:
            edge['passage_highlight'] = self.passage[0]
        elif self.last_passage and now - self.last_passage[1] < self.HIGHLIGHT_SECONDS:
            edge['passage_highlight'] = self.last_passage[0]
        if self.next_passages:
            kind, start = self.next_passages[0]
            edge['next_passage'] = {'kind': kind, 'seconds': ceil(start - now)}
        present = bool(self.count)
        state = {'simulated': True, 'transport': 'simulation', 'connected': connected,
                 'sensor': {'model': 'sr05', 'ready': connected}, 'edge': edge,
                 'radar': {'boot_id': 'room-demo', 'session': 'room-demo', 'status': 'occupied' if present else 'clear',
                           'target': 1 if blocked else 2 if present else 0} if connected else {},
                 'received_frames': seq, 'link_metrics': {'polls_failed': failures,
                     'frame_age_ms': round((frame_elapsed % 0.1) * 1000) if connected else None}}
        state['occupancy'] = room_occupancy(state)
        return state

    def request(self, path, body=None):
        with self.lock:
            now = self.clock()
            blocked = self.advance(now)
            if body is None and path == '/api/status':
                return 200, self.snapshot(now, blocked)
            if body is None and path == '/api/ports':
                return 200, []
            if path == '/api/demo' and body in ({'action': 'pause'}, {'action': 'resume'}):
                if body['action'] == 'pause' and self.paused_at is None:
                    self.paused_at = now
                    self.passage = self.calibration = self.last_passage = None
                    self.next_passages.clear()
                elif body['action'] == 'resume' and self.paused_at is not None:
                    self.frames_before_pause += int((self.paused_at - self.frame_origin) * 10)
                    self.failures_before_resume += int((now - self.paused_at) * 2) + 1
                    self.frame_origin, self.paused_at = now, None
                return 200, {'ok': True}
            if body is None or path not in ('/api/demo', '/api/calibrate', '/api/initialize'):
                return 404, {'error': 'Thao tác này không có trong bản mô phỏng.'}
            if self.paused_at is not None or blocked or self.calibration is not None:
                return 400, {'error': 'Chờ luồng dữ liệu hoạt động và hai vùng cửa trống.'}
            if self.next_passages:
                return 400, {'error': 'Chờ kịch bản vào và ra hoàn tất trước khi bắt đầu lượt mới.'}
            if path == '/api/calibrate':
                number = body.get('initial_count')
                if 'initial_count' in body:
                    if type(number) is not int or not 0 <= number <= 199:
                        return 400, {'error': 'Nhập số người ban đầu từ 0 đến 199 để chạy kịch bản.'}
                elif body.get('empty_confirmed') is not True:
                    return 400, {'error': 'Xác nhận hai vùng cửa trống để lấy nền.'}
                self.calibration, self.count = (now, number), None
            elif path == '/api/initialize' and body.get('confirmed') is True:
                number = body.get('number')
                if type(number) is not int or not 0 <= number <= 200:
                    return 400, {'error': 'Nhập số người mô phỏng từ 0 đến 200.'}
                self.initialize(number)
            elif path == '/api/demo' and body.get('action') in ('in', 'out', 'turn'):
                kind = body['action']
                if self.count is None or (kind == 'out' and self.count == 0) or (kind == 'in' and self.count == 200):
                    return 400, {'error': 'Lượt này cần số người mô phỏng phù hợp.'}
                self.passage = (kind, now)
            else:
                return 400, {'error': 'Thao tác mô phỏng chưa hợp lệ.'}
            return 200, {'ok': True}
