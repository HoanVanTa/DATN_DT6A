import unittest

from radar import RadarStream


class RadarStreamTests(unittest.TestCase):
    def setUp(self):
        self.radar = RadarStream()
        self.packet = {'boot_id': 'esp', 'seq': 1, 't_ms': 200, 'revision': 1,
                       'target': 2, 'present': True}

    def test_repeated_or_malformed_packets_do_not_keep_presence_fresh(self):
        self.radar.ingest(self.packet, now=10)
        self.assertEqual(self.radar.snapshot(now=10)['status'], 'occupied')
        self.radar.ingest(self.packet, now=11)
        for invalid in ({'target': 2, 'present': False}, {'seq': True}, {'target': 4},
                        {'present': 1}, {'boot_id': ''}):
            self.radar.ingest({**self.packet, 'seq': 2, **invalid}, now=11)
        self.assertEqual(self.radar.snapshot(now=11.3), {'status': 'stale'})

    def test_explicit_signal_loss_settling_and_empty_are_distinct(self):
        self.radar.ingest(self.packet, now=10)
        self.radar.ingest({**self.packet, 'seq': 2, 't_ms': 400, 'target': None, 'present': None}, now=10.2)
        self.assertEqual(self.radar.snapshot(now=10.2)['status'], 'no_signal')
        self.radar.ingest({**self.packet, 'seq': 3, 't_ms': 600, 'target': 0, 'present': None}, now=10.4)
        self.assertEqual(self.radar.snapshot(now=10.4)['status'], 'settling')
        self.radar.ingest({**self.packet, 'seq': 4, 't_ms': 800, 'target': 0, 'present': False}, now=10.6)
        self.assertEqual(self.radar.snapshot(now=10.6)['status'], 'clear')

    def test_host_and_device_gaps_change_session_even_without_a_poll(self):
        self.radar.ingest(self.packet, now=10)
        self.radar.ingest({**self.packet, 'seq': 2, 't_ms': 1600}, now=10.1)
        self.assertEqual(self.radar.snapshot(now=10.1)['session'], 2)
        self.radar.ingest({**self.packet, 'seq': 3, 't_ms': 1800}, now=12)
        self.assertEqual(self.radar.snapshot(now=12)['session'], 3)
        self.radar.reset()
        self.assertEqual(self.radar.snapshot(now=12), {'status': 'waiting'})
        self.radar.ingest(self.packet, now=12.2)
        self.assertEqual(self.radar.snapshot(now=12.2)['session'], 4)

    def test_diagnostics_are_reported_only_for_active_targets(self):
        details = {'distance_cm': 164, 'energy': 56}
        self.radar.ingest({**self.packet, 'stationary': details, 'moving': details}, now=10)
        snapshot = self.radar.snapshot(now=10)
        self.assertEqual(snapshot['stationary'], details)
        self.assertIsNone(snapshot['moving'])
        self.radar.ingest({**self.packet, 'seq': 2, 't_ms': 400,
                           'stationary': {'distance_cm': 164, 'energy': 255}}, now=10.2)
        self.assertIsNone(self.radar.snapshot(now=10.2)['stationary'])
        self.assertEqual(self.radar.snapshot(now=10.2)['status'], 'occupied')


if __name__ == '__main__':
    unittest.main()
