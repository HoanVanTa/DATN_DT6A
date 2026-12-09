import unittest

from room_demo import RoomDemo


class RoomDemoTests(unittest.TestCase):
    def setUp(self):
        self.now = 0
        self.room = RoomDemo(clock=lambda: self.now)

    def edge(self, at):
        self.now = at
        code, data = self.room.request('/api/status')
        self.assertEqual(code, 200)
        return data['edge']

    def test_calibration_starts_entrance_and_delays_exit_for_one_minute(self):
        code, _ = self.room.request('/api/calibrate', {'initial_count': 2})
        self.assertEqual(code, 200)
        self.assertEqual(self.edge(1)['quality'], 'calibrating')

        initialized = self.edge(2)
        self.assertEqual(initialized['room_count'], 2)
        self.assertEqual(initialized['next_passage'], {'kind': 'in', 'seconds': 3})
        entering = self.edge(5.1)
        self.assertEqual(entering['passage_highlight'], 'in')
        self.assertTrue(entering['blocked_a'])
        self.assertFalse(entering['blocked_b'])

        entered = self.edge(6.7)
        self.assertEqual(entered['room_count'], 3)
        self.assertEqual(entered['next_passage'], {'kind': 'out', 'seconds': 60})
        self.assertEqual(entered['passage_highlight'], 'in')
        code, _ = self.room.request('/api/demo', {'action': 'out'})
        self.assertEqual(code, 400)

        waiting = self.edge(66.64)
        self.assertEqual(waiting['room_count'], 3)
        self.assertFalse(waiting['doorway_pending'])
        leaving = self.edge(66.7)
        self.assertEqual(leaving['passage_highlight'], 'out')
        self.assertTrue(leaving['blocked_b'])
        self.assertFalse(leaving['blocked_a'])

        finished = self.edge(68.4)
        self.assertEqual(finished['passage_highlight'], 'out')
        self.assertEqual((finished['room_count'], finished['entered'], finished['exited']), (2, 1, 1))
        self.assertNotIn('passage_highlight', self.edge(71))

    def test_schedule_catches_up_after_no_polls_and_runs_only_once(self):
        self.room.request('/api/calibrate', {'initial_count': 2})
        result = self.edge(90)
        self.assertEqual((result['room_count'], result['entered'], result['exited']), (2, 1, 1))
        self.assertEqual([event['kind'] for event in result['events']], ['initialize', 'in', 'out'])
        self.assertEqual(self.edge(180)['events'], result['events'])

    def test_invalid_initial_count_does_not_start_scenario(self):
        for invalid in (None, True, 2.5, 200):
            with self.subTest(invalid=invalid):
                code, _ = self.room.request('/api/calibrate', {'initial_count': invalid})
                self.assertEqual(code, 400)
        self.assertEqual(self.edge(5)['room_count'], 0)
