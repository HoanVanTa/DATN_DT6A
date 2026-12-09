"""Doorway API uses the real engine's count validity and confirmation rules."""
from pathlib import Path
import sys
import threading
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from people_service import PeopleService


class SensorFixture:
    """An engine with synthetic frames; no serial port or reader thread."""

    def __init__(self, engine):
        self.engine = engine
        self.lock = threading.RLock()
        self.seq = 0

    def frame(self):
        self.seq += 1
        self.engine.ingest({
            'type': 'tof_frame', 'boot_id': 'fixture', 'seq': self.seq,
            't_ms': self.seq * 200, 'distance_mm': [2200] * 64,
            'target_status': [5] * 64, 'nb_target_detected': [1] * 64,
        }, now=time.monotonic())

    def calibrate(self):
        self.frame()
        self.engine.calibration_start(True)
        for _ in range(45):
            self.frame()
        self.frame()

    def snapshot(self):
        return {'edge': self.engine.snapshot()}


class PeopleServiceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from People_Count_Local.edge import EdgeEngine
        except ImportError as error:
            raise unittest.SkipTest('Run with People_Count_Local/.venv for sensor tests') from error
        cls.engine_class = EdgeEngine

    def setUp(self):
        self.service = PeopleService()
        self.app = SensorFixture(self.engine_class())
        self.app.engine.configure({'min_area': 6})
        self.service.app = self.app

    def test_doorway_configuration_preserves_detection_settings_and_invalidates_count(self):
        self.app.engine.room_count, self.app.engine.room_valid = 3, True
        self.assertEqual(self.service.request('/api/configure', {
            'mode': 'doorway', 'axis': 'col', 'entry_low_to_high': False,
        })[0], 200)
        state = self.service.snapshot()['edge']
        self.assertEqual(state['config']['mode'], 'doorway')
        self.assertEqual(state['config']['axis'], 'col')
        self.assertFalse(state['config']['entry_low_to_high'])
        self.assertEqual(state['config']['min_area'], 6)
        self.assertFalse(state['room_valid'])

    def test_configuration_rejects_unexposed_algorithm_parameters_without_mutation(self):
        before = dict(self.app.engine.config)
        for body in ({'eps': 2}, {'mode': 'doorway', 'min_area': 2}, {},
                     {'mode': 'invalid'}, {'axis': 'diagonal'},
                     {'entry_low_to_high': 'true'}, []):
            with self.subTest(body=body):
                self.assertEqual(self.service.request('/api/configure', body)[0], 400)
                self.assertEqual(self.app.engine.config, before)

    def test_initial_count_requires_doorway_then_good_background(self):
        body = {'number': 2, 'confirmed': True}
        self.assertEqual(self.service.request('/api/initialize', body)[0], 400)
        self.service.request('/api/configure', {'mode': 'doorway'})
        self.assertEqual(self.service.request('/api/initialize', body)[0], 400)
        self.app.calibrate()
        self.assertEqual(self.service.request('/api/initialize', body)[0], 200)
        state = self.service.snapshot()['edge']
        self.assertTrue(state['room_valid'])
        self.assertEqual(state['room_count'], 2)
        self.assertEqual(state['events'][-1]['kind'], 'initialize')

    def test_guided_calibration_restarts_direction_setup_and_requires_a_trial(self):
        self.service.request('/api/configure', {'mode': 'doorway'})
        self.app.calibrate()
        self.assertEqual(self.service.request('/api/initialize', {'number': 1, 'confirmed': True})[0], 200)
        self.assertEqual(self.service.request('/api/calibrate', {'empty_confirmed': True, 'doorway_setup': True})[0], 200)
        state = self.service.snapshot()['edge']
        self.assertFalse(state['room_valid'])
        self.assertEqual((state['config']['mode'], state['config']['min_area']), ('view', 3))
        self.assertEqual(self.service.request('/api/direction', {'action': 'start'})[0], 400)
        self.app.calibrate()
        self.assertEqual(self.service.request('/api/direction', {'action': 'start'})[0], 200)
        self.assertEqual(self.service.snapshot()['edge']['direction_trial']['state'], 'waiting')
        self.assertEqual(self.service.request('/api/direction', {'action': 'apply'})[0], 400)

    def test_initial_count_rejects_unconfirmed_invalid_or_extra_fields(self):
        self.service.request('/api/configure', {'mode': 'doorway'})
        self.app.calibrate()
        for body in ({'number': 2, 'confirmed': False}, {'number': 2, 'confirmed': 'true'},
                     {'number': True, 'confirmed': True}, {'number': -1, 'confirmed': True},
                     {'number': 201, 'confirmed': True}, {'number': 1.5, 'confirmed': True},
                     {'number': 2}, {'number': 2, 'confirmed': True, 'force': True}):
            with self.subTest(body=body):
                self.assertEqual(self.service.request('/api/initialize', body)[0], 400)
                self.assertFalse(self.app.engine.room_valid)
        self.assertFalse(self.app.engine.events)

    def test_initial_count_rejects_stale_last_good_frame(self):
        self.service.request('/api/configure', {'mode': 'doorway'})
        self.app.calibrate()
        self.assertEqual(self.app.engine.quality, 'good')
        self.app.engine.last_at -= 4
        self.assertEqual(self.service.request('/api/initialize', {
            'number': 2, 'confirmed': True,
        })[0], 400)
        self.assertFalse(self.app.engine.room_valid)

    def test_new_routes_cannot_be_used_as_get_or_arbitrary_engine_actions(self):
        for path in ('/api/direction', '/api/configure', '/api/initialize'):
            self.assertEqual(self.service.request(path)[0], 404)
        self.assertEqual(self.service.request('/api/command', {'action': 'reset'})[0], 404)


if __name__ == '__main__':
    unittest.main()
