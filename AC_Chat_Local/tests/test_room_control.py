"""Deterministic room-policy checks with synthetic counts and a recording device."""
from collections import deque
from copy import deepcopy
import csv
import io
import json
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import Command
from device import DeviceError, MULTI
from room_control import DEFAULTS, RoomControl, validate_policy


class Clock:
    def __init__(self):
        self.now = 0

    def __call__(self):
        return self.now

    def advance(self, seconds):
        self.now += seconds


class RecordingController:
    def __init__(self, path, mode='simulation'):
        self.config_path = path
        self.config = {'mode': mode, 'device_url': 'http://192.168.1.20:8080'}
        self.lock = threading.RLock()
        self.log = deque(maxlen=200)
        self.sent = []
        self.failure = None
        self.response = {'status': 'sent', 'ir_sent': True}
        self.data = {
            'online': True, 'configuring': False, 'firmware': MULTI, 'boot_id': 'ac-boot',
            'state': {'slot': 0, 'profile': 'Test room', 'power': True, 'temperature': 26, 'fan': 0},
            'capabilities': {'backend': 'native', 'generation': 1, 'temp_min': 18,
                             'temp_max': 30, 'fan_mask': 1},
        }

    def status(self):
        return deepcopy(self.data)

    def choice_target(self, status):
        state = status.get('state') or {}
        return (self.config['mode'], self.config['device_url'], status.get('boot_id'),
                state.get('slot'), state.get('profile'))

    def device(self):
        return self

    def execute(self, command, identity, expected_target=None, before_send=None):
        if before_send is not None and not before_send():
            return {'status': 'held'}
        self.sent.append((command, identity))
        if self.failure:
            raise self.failure
        if self.response.get('status') == 'sent' and self.response.get('ir_sent'):
            if command.action == 'temperature':
                self.data['state'].update(power=True, temperature=command.value)
            elif command.action == 'power':
                self.data['state']['power'] = command.value
        return dict(self.response)


class PeopleFixture:
    def __init__(self):
        self.code = 200
        self.data = {
            'usb_connected': True, 'sensor': {'ready': True},
            'radar': {'status': 'occupied', 'boot_id': 'sensor-boot', 'session': 1, 'revision': 1},
            'edge': {'quality': 'good', 'room_valid': True, 'room_count': 2,
                     'in_view_count': 1, 'background_zones': 64, 'fps': 5,
                     'gate_clear': True, 'room_revision': 1,
                     'entered': 3, 'exited': 1, 'config': {'mode': 'doorway'},
                     'frame': {'boot_id': 'sensor-boot', 'seq': 10}},
        }

    def __call__(self):
        return self.code, deepcopy(self.data)


class RoomControlTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.clock = Clock()
        self.controller = RecordingController(Path(self.tmp.name) / 'config.json')
        self.people = PeopleFixture()
        self.room = RoomControl(self.controller, self.people, clock=self.clock, start=False)

    def tearDown(self):
        self.room.close()
        self.tmp.cleanup()

    def enable(self, policy=None):
        body = {'enabled': True}
        if policy is not None:
            body['policy'] = policy
        return self.room.configure(body)

    def test_esp32_runs_automation_and_web_never_sends_climate_commands(self):
        self.controller.config['mode'] = 'hardware'
        board = {'enabled': False, 'reason': 'Tắt', 'room_count': -1, 'target_temperature': -1,
                 'policy': {**DEFAULTS, 'empty_off': True}}
        self.controller.data['door_auto'] = board
        self.controller.request = Mock(return_value={**board, 'enabled': True, 'reason': 'Chờ cảm biến'})
        view = self.enable()
        self.controller.request.assert_called_once_with('/api/door-auto', {'boot_id': 'ac-boot', 'enabled': 'true'}, form=True)
        self.assertTrue(view['enabled'])
        self.assertEqual(view['source'], 'esp32')
        self.assertIsNone(view['room_count'])
        self.room.tick()
        self.clock.advance(600)
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        offline = self.room.status_snapshot(None)
        self.assertFalse(offline['reachable'])
        self.assertIsNone(offline['enabled'])

    def ready_to_send(self):
        self.room.tick()
        self.clock.advance(DEFAULTS['stable_seconds'])

    def test_policy_validates_ranges_types_and_group_order(self):
        invalid = [None, [], {'unknown': 1}, {'small_max': True}, {'small_max': 0},
                   {'small_max': 4, 'medium_max': 4}, {'medium_max': 200},
                   {'small_temp': 15}, {'medium_temp': 31}, {'large_temp': 25.5},
                   {'stable_seconds': 14}, {'stable_seconds': 301},
                   {'cooldown_seconds': 119}, {'cooldown_seconds': 1801},
                   {'empty_seconds': 179}, {'empty_seconds': 3601}, {'empty_off': 1}]
        for value in invalid:
            with self.subTest(value=value), self.assertRaises(ValueError):
                validate_policy(value)
        policy = validate_policy({'small_temp': 28})
        self.assertEqual(policy['small_temp'], 28)
        self.assertEqual(policy['medium_temp'], DEFAULTS['medium_temp'])
        self.assertEqual(DEFAULTS['small_temp'], 27)

    def test_requires_valid_room_count_and_never_uses_view_count_as_population(self):
        self.people.data['edge'].update(room_valid=False, in_view_count=8, room_count=2)
        self.enable()
        self.room.tick()
        self.clock.advance(1000)
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        self.assertIsNone(self.room.snapshot()['room_count'])
        self.assertIn('số người ban đầu', self.room.snapshot()['reason'])

    def test_stale_or_uncalibrated_data_resets_dwell_instead_of_becoming_zero(self):
        self.enable()
        for quality in ('stale', 'uncalibrated', 'calibrating', 'low_quality', 'ambiguous'):
            with self.subTest(quality=quality):
                self.people.data['edge']['quality'] = 'good'
                self.room.tick()
                self.clock.advance(20)
                self.people.data['edge']['quality'] = quality
                self.room.tick()
                self.assertIsNone(self.room.snapshot()['room_count'])
                self.people.data['edge']['quality'] = 'good'
                self.room.tick()
                self.clock.advance(20)
                self.room.tick()
                self.assertEqual(self.controller.sent, [])

    def test_absent_sensor_invalid_count_and_view_mode_never_emit(self):
        cases = [lambda: self.people.data.update(usb_connected=False),
                 lambda: self.people.data['sensor'].update(ready=False),
                 lambda: self.people.data['edge'].update(room_count=None),
                 lambda: self.people.data['edge'].update(room_count=True),
                 lambda: self.people.data['edge'].update(room_count=-1),
                 lambda: self.people.data['edge']['config'].update(mode='view'),
                 lambda: self.people.data['edge'].update(frame={})]
        for mutate in cases:
            with self.subTest(mutate=mutate):
                self.people = PeopleFixture()
                self.room.people = self.people
                self.enable()
                mutate()
                self.room.tick()
                self.clock.advance(1000)
                self.room.tick()
                self.assertEqual(self.controller.sent, [])

    def test_dwell_then_one_adjustment_and_no_duplicate_for_same_requested_state(self):
        self.enable()
        self.room.tick()
        self.clock.advance(29)
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        self.clock.advance(1)
        self.room.tick()
        self.assertEqual(self.controller.sent[0][0], Command('temperature', 27))
        self.assertTrue(self.controller.sent[0][1].startswith('room-'))
        self.clock.advance(1000)
        self.room.tick()
        self.assertEqual(len(self.controller.sent), 1)
        self.assertEqual(self.room.snapshot()['events'][-1]['kind'], 'adjustment')
        self.assertIn('Mô phỏng', self.room.snapshot()['events'][-1]['message'])
        self.assertIn('chưa có phản hồi vật lý', self.room.snapshot()['events'][-1]['message'])

    def test_waits_at_door_and_restarts_stability_timer_after_passage(self):
        self.controller.data['state']['temperature'] = 27
        self.enable()
        self.ready_to_send()
        self.people.data['edge']['doorway_pending'] = True
        self.room.tick()
        self.assertIn('Đang xác nhận lượt qua cửa', self.room.snapshot()['reason'])
        self.assertEqual(self.controller.sent, [])
        self.people.data['edge']['doorway_pending'] = False
        self.people.data['edge']['room_count'] = 3
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        self.clock.advance(DEFAULTS['stable_seconds'])
        self.room.tick()
        self.assertEqual([item[0] for item in self.controller.sent], [Command('temperature', 26)])

    def test_group_stability_and_cooldown_between_different_targets(self):
        self.enable()
        self.room.tick()
        self.clock.advance(15)
        self.people.data['edge']['room_count'] = 1
        self.room.tick()
        self.clock.advance(15)
        self.room.tick()
        self.assertEqual(len(self.controller.sent), 1)
        self.people.data['edge']['room_count'] = 3
        self.clock.advance(1)
        self.room.tick()
        self.clock.advance(30)
        self.room.tick()
        self.assertEqual(len(self.controller.sent), 1)
        self.clock.advance(149)
        self.room.tick()
        self.assertEqual([row[0] for row in self.controller.sent],
                         [Command('temperature', 27), Command('temperature', 26)])
        ids = [row['id'] for row in self.room.snapshot()['events']]
        self.assertEqual(len(ids), len(set(ids)))

    def test_manual_override_stops_policy_and_records_reason(self):
        self.enable()
        self.ready_to_send()
        self.room.manual_override('Bạn vừa đặt 22°C')
        self.room.tick()
        self.clock.advance(1000)
        self.room.tick()
        self.assertFalse(self.room.snapshot()['enabled'])
        self.assertEqual(self.controller.sent, [])
        self.assertEqual(self.room.snapshot()['events'][-1]['kind'], 'manual')
        self.assertIn('22°C', self.room.snapshot()['reason'])

    def test_device_or_profile_binding_change_stops_before_send(self):
        cases = [lambda: self.controller.config.update(device_url='http://192.168.1.21:8080'),
                 lambda: self.controller.data.update(boot_id='new-ac-boot'),
                 lambda: self.controller.data['state'].update(slot=1),
                 lambda: self.controller.data['state'].update(profile='Other'),
                 lambda: self.controller.data['capabilities'].update(generation=2),
                 lambda: self.controller.data.update(configuring=True),
                 lambda: self.controller.data.update(online=False)]
        for mutate in cases:
            with self.subTest(mutate=mutate):
                self.controller = RecordingController(Path(self.tmp.name) / 'config.json')
                self.room = RoomControl(self.controller, self.people, clock=self.clock, start=False)
                self.enable()
                self.ready_to_send()
                mutate()
                self.room.tick()
                self.assertFalse(self.room.snapshot()['enabled'])
                self.assertEqual(self.controller.sent, [])

    def test_sensor_restart_stops_automation(self):
        self.enable()
        self.room.tick()
        self.people.data['edge']['frame']['boot_id'] = 'new-sensor-boot'
        self.room.tick()
        self.assertFalse(self.room.snapshot()['enabled'])
        self.assertEqual(self.controller.sent, [])
        self.assertIn('Cảm biến vừa khởi động', self.room.snapshot()['reason'])

    def test_uncertain_send_disables_and_is_never_retried(self):
        cases = [('exception', DeviceError('Yêu cầu có thể đã thực hiện.')),
                 ('status', {'status': 'unknown', 'ir_sent': False}),
                 ('no_ir', {'status': 'sent', 'ir_sent': False})]
        for kind, value in cases:
            with self.subTest(kind=kind):
                self.controller = RecordingController(Path(self.tmp.name) / 'config.json', 'hardware')
                self.room = RoomControl(self.controller, self.people, clock=self.clock, start=False)
                if kind == 'exception':
                    self.controller.failure = value
                else:
                    self.controller.response = value
                self.enable()
                self.ready_to_send()
                self.room.tick()
                self.assertFalse(self.room.snapshot()['enabled'])
                self.clock.advance(1000)
                self.room.tick()
                self.assertEqual(len(self.controller.sent), 1)
                self.assertEqual(self.room.snapshot()['events'][-1]['kind'], 'error')
                self.assertIn('không tự gửi lại', self.room.snapshot()['reason'])

    def test_zero_requires_off_opt_in_and_its_own_delay(self):
        self.people.data['edge']['room_count'] = 0
        self.people.data['radar']['status'] = 'clear'
        self.enable()
        self.room.tick()
        self.clock.advance(1000)
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        self.assertIn('giữ nguyên', self.room.snapshot()['reason'])
        self.enable({'empty_off': True, 'empty_seconds': 180})
        self.room.tick()
        self.clock.advance(179)
        self.room.tick()
        self.assertEqual(self.controller.sent, [])
        self.clock.advance(1)
        self.room.tick()
        self.assertEqual(self.controller.sent[0][0], Command('power', False))
        self.clock.advance(1000)
        self.room.tick()
        self.assertEqual(len(self.controller.sent), 1)

    def test_presence_vetoes_zero_and_loss_cannot_become_empty(self):
        self.people.data['edge']['room_count'] = 0
        self.enable({'empty_off': True, 'empty_seconds': 180})
        for status in ('occupied', 'no_signal', 'stale', 'settling', 'waiting'):
            self.people.data['radar']['status'] = status
            self.room.tick()
            self.clock.advance(181)
            self.room.tick()
            self.assertIsNone(self.room.snapshot()['room_count'])
            self.assertEqual(self.controller.sent, [])

    def test_radar_clear_never_overwrites_a_positive_count(self):
        self.enable()
        self.ready_to_send()
        self.people.data['radar']['status'] = 'clear'
        self.room.tick()
        self.assertIn('radar báo trống', self.room.snapshot()['reason'])
        self.assertEqual(self.people.data['edge']['room_count'], 2)
        self.assertEqual(self.controller.sent, [])

    def test_new_radar_session_and_door_activity_restart_empty_timer(self):
        self.people.data['edge']['room_count'] = 0
        self.people.data['radar']['status'] = 'clear'
        self.enable({'empty_off': True, 'empty_seconds': 180})
        self.room.tick()
        for state, changes in (
            ('radar', {'session': 2}),
            ('radar', {'revision': 2}),
            ('edge', {'entered': 4, 'exited': 2}),
            ('edge', {'room_revision': 2}),
            ('edge', {'gate_clear': False}),
            ('edge', {'gate_clear': True}),
        ):
            self.clock.advance(180)
            self.people.data[state].update(changes)
            self.room.tick()
            self.assertEqual(self.controller.sent, [])
        self.clock.advance(180)
        self.room.tick()
        self.assertEqual([row[0] for row in self.controller.sent], [Command('power', False)])

    def test_rechecks_radar_after_waiting_for_device_status(self):
        self.people.data['edge']['room_count'] = 0
        self.people.data['radar']['status'] = 'clear'
        self.enable({'empty_off': True, 'empty_seconds': 180})
        self.room.tick()
        self.clock.advance(180)
        status = self.controller.status()

        def late_status():
            self.people.data['radar']['status'] = 'occupied'
            return status

        self.controller.status = late_status
        self.room.tick()
        self.assertEqual(self.controller.sent, [])

    def test_hardware_enable_checks_profile_capabilities_before_any_send(self):
        self.controller.config['mode'] = 'hardware'
        for mutate in (lambda: self.controller.data.update(configuring=True),
                       lambda: self.controller.data['state'].update(slot=-1),
                       lambda: self.controller.data.update(capabilities=None),
                       lambda: self.controller.data['capabilities'].update(temp_max=25)):
            saved = deepcopy(self.controller.data)
            with self.subTest(mutate=mutate), self.assertRaises((ValueError, DeviceError)):
                mutate()
                self.enable()
            self.controller.data = saved
        self.assertEqual(self.controller.sent, [])
        self.assertFalse(self.room.snapshot()['enabled'])

    def test_chat_distinguishes_unknown_view_clusters_and_confirmed_room_zero(self):
        edge = self.people.data['edge']
        edge['quality'] = 'stale'
        self.people.data['radar']['status'] = 'waiting'
        answer, action, _ = self.room.reply('Trong phòng có bao nhiêu người?')
        self.assertEqual(action, 'people_status')
        self.assertIn('không được xem là 0', answer)
        self.people.data['radar']['status'] = 'occupied'
        self.assertIn('LD2410C phát hiện có người', self.room.reply('phòng còn người không')[0])
        self.people.data['radar']['status'] = 'waiting'
        edge['quality'] = 'uncalibrated'
        self.assertIn('chưa lấy nền', self.room.reply('đếm người thế nào')[0])
        edge.update(quality='good', room_valid=False, in_view_count=0)
        answer = self.room.reply('cảm biến đang đếm mấy người')[0]
        self.assertIn('0 cụm', answer)
        self.assertIn('chưa phải tổng người', answer)
        edge.update(room_valid=True, room_count=0)
        self.people.data['radar']['status'] = 'clear'
        self.assertIn('0 người trong phòng', self.room.reply('số người hiện tại')[0])
        self.assertIsNone(self.room.reply('đặt nhiệt độ 22'))
        self.assertEqual(self.controller.sent, [])

    def test_room_policy_router_does_not_swallow_fan_auto_command(self):
        self.assertIsNone(self.room.reply('đặt quạt điều hòa về tự động'))

    def test_policy_persists_but_restart_never_reenables_automation(self):
        self.enable({'small_temp': 28, 'stable_seconds': 45})
        saved = json.loads(self.room.policy_path.read_text(encoding='utf-8'))
        self.assertEqual(saved['small_temp'], 28)
        self.assertNotIn('enabled', saved)
        restarted = RoomControl(self.controller, self.people, clock=self.clock, start=False)
        try:
            self.assertEqual(restarted.snapshot()['policy']['stable_seconds'], 45)
            self.assertFalse(restarted.snapshot()['enabled'])
            self.assertIsNone(restarted.binding)
            restarted.tick()
            self.assertEqual(self.controller.sent, [])
        finally:
            restarted.close()

    def test_history_survives_restart_and_csv_distinguishes_count_from_command(self):
        self.enable()
        self.ready_to_send()
        self.room.tick()
        self.room.tick()  # No new event when the observation is unchanged.
        self.people.data['edge'].update(quality='stale', room_issue='signal_gap')
        self.room.tick()
        self.room.tick()

        restarted = RoomControl(self.controller, self.people, clock=self.clock, start=False)
        self.assertFalse(restarted.snapshot()['enabled'])
        self.assertEqual(restarted.snapshot()['events'], [])
        recent = restarted.history.recent()
        self.assertEqual([row['kind'] for row in recent], ['waiting', 'adjustment', 'occupancy', 'policy'])
        self.assertEqual(recent[0]['room_issue'], 'signal_gap')
        self.assertNotIn('count', recent[0])
        adjustment = recent[1]
        self.assertEqual((adjustment['mode'], adjustment['result']), ('simulation', 'simulated'))
        self.assertEqual((adjustment['count'], adjustment['entered'], adjustment['exited']), (2, 3, 1))
        self.assertEqual((adjustment['previous_temperature'], adjustment['temperature']), (26, 27))
        self.assertEqual(adjustment['stable_for_seconds'], 30)
        self.assertTrue(adjustment['time'].endswith('+07:00'))
        self.assertEqual(adjustment['request_id'], self.controller.sent[0][1])
        rows = list(csv.DictReader(io.StringIO(restarted.history.export_csv().decode('utf-8-sig'))))
        self.assertEqual([row['event'] for row in rows], ['policy', 'occupancy', 'adjustment', 'waiting'])
        self.assertEqual((rows[2]['room_count'], rows[2]['target_c'], rows[2]['result']), ('2', '27', 'simulated'))
        self.assertEqual((rows[-1]['room_count'], rows[-1]['target_c']), ('', ''))

    def test_history_write_failure_does_not_disable_policy(self):
        self.room.history.path = Path(self.tmp.name)
        self.enable()
        self.ready_to_send()
        self.room.tick()
        self.assertEqual(len(self.controller.sent), 1)
        self.assertTrue(self.room.snapshot()['enabled'])
        self.assertIn('chưa được lưu', self.room.snapshot()['history_warning'])


class RoomPipelineTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
        try:
            from People_Count_Local.edge import EdgeEngine
        except ImportError as error:
            raise unittest.SkipTest('Run with People_Count_Local/.venv for full sensor pipeline') from error
        cls.engine_class = EdgeEngine

    def test_real_calibration_crossing_count_policy_and_stale_hold(self):
        from people_service import PeopleService

        clock = Clock()
        clock.now = time.monotonic()
        engine = self.engine_class()
        engine.configure({'min_area': 6})

        class SyntheticSensor:
            """Same shared service surface, driven by 64-zone frames, without USB."""
            def __init__(self):
                self.lock = threading.RLock()
                self.engine = engine
                self.seq = 0

            def snapshot(self):
                return {'usb_connected': True, 'sensor': {'ready': True},
                        'radar': {'status': 'occupied', 'boot_id': 'synthetic-doorway',
                                  'session': 1, 'revision': 1},
                        'edge': engine.snapshot(now=clock())}

            def frame(self, col=None):
                self.seq += 1
                clock.advance(.2)
                distances = [2200] * 64
                if col is not None:
                    for row in range(2, 5):
                        for column in range(col, col + 2):
                            distances[row * 8 + column] = 1000
                engine.ingest({'type': 'tof_frame', 'boot_id': 'synthetic-doorway',
                               'seq': self.seq, 't_ms': self.seq * 200,
                               'distance_mm': distances, 'target_status': [5] * 64,
                               'nb_target_detected': [1] * 64}, now=clock())

        sensor = SyntheticSensor()
        people = PeopleService()
        people.app = sensor
        sensor.frame()
        self.assertEqual(people.request('/api/calibrate', {'empty_confirmed': True})[0], 200)
        for _ in range(45):
            sensor.frame()
        sensor.frame()
        self.assertEqual(people.snapshot()['edge']['background_zones'], 64)
        self.assertEqual(people.request('/api/configure', {
            'mode': 'doorway', 'axis': 'col', 'entry_low_to_high': True,
        })[0], 200)
        self.assertEqual(people.request('/api/initialize', {'number': 2, 'confirmed': True})[0], 200)

        with tempfile.TemporaryDirectory() as folder:
            controller = RecordingController(Path(folder) / 'config.json')
            controller.data['state']['temperature'] = 27
            room = RoomControl(controller, lambda: people.request('/api/status'), clock=clock, start=False)
            try:
                room.configure({'enabled': True})
                room.tick()
                # A six-cell object crosses from the low columns to high columns.
                # The real DBSCAN/Kalman/assignment/crossing code updates occupancy.
                for col in range(7):
                    for _ in range(5):
                        sensor.frame(col)
                        room.tick()
                state = people.snapshot()['edge']
                self.assertTrue(state['room_valid'])
                self.assertEqual(state['room_count'], 3)
                self.assertEqual(state['entered'], 1)
                self.assertEqual(state['events'][-1]['kind'], 'in')
                self.assertEqual(controller.sent, [])
                for _ in range(160):
                    sensor.frame()
                    room.tick()
                self.assertEqual([item[0] for item in controller.sent], [Command('temperature', 26)])
                adjustment = [event for event in room.snapshot()['events'] if event['kind'] == 'adjustment']
                self.assertEqual(len(adjustment), 1)
                self.assertEqual(adjustment[0]['count'], 3)
                self.assertIn('3 người', room.reply('có bao nhiêu người trong phòng')[0])

                clock.advance(4)
                self.assertEqual(people.snapshot()['edge']['quality'], 'stale')
                self.assertFalse(people.snapshot()['edge']['room_valid'])
                room.tick()
                self.assertIsNone(room.snapshot()['room_count'])
                # Even fresh frames cannot silently restore a lost room count.
                for _ in range(160):
                    sensor.frame()
                    room.tick()
                self.assertFalse(people.snapshot()['edge']['room_valid'])
                clock.advance(300)
                room.tick()
                self.assertEqual(len(controller.sent), 1)
            finally:
                room.close()


if __name__ == '__main__':
    unittest.main()
