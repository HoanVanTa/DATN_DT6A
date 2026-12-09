"""Automatic commands bind to the exact device/profile read by the transport."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import Command
from device import DeviceError, HttpDevice, MULTI


class TargetTests(unittest.TestCase):
    def test_new_sensor_activity_during_status_prevents_ir_post(self):
        device = HttpDevice('http://127.0.0.1:8080', 'unused-key')
        status = {'firmware': MULTI, 'boot_id': 'boot-a', 'state': {'slot': 1, 'profile': 'Room A'},
                  'capabilities': {'generation': 1, 'backend': 'native'}}
        expected = ('boot-a', 1, 'Room A', 1)
        with patch.object(device, 'status', return_value=status), patch.object(device, 'multi_command') as post:
            result = device.execute(Command('power', False), 'automatic-test',
                                    expected_target=expected, before_send=lambda: False)
            self.assertEqual(result['status'], 'held')
            post.assert_not_called()

    def test_changed_target_is_rejected_before_post(self):
        device = HttpDevice('http://127.0.0.1:8080', 'unused-key')
        original = {'firmware': MULTI, 'boot_id': 'boot-a',
                    'state': {'slot': 1, 'profile': 'Room A'}, 'capabilities': {'generation': 1}}
        expected = ('boot-a', 1, 'Room A', 1)
        for kind in ('boot', 'slot', 'profile', 'generation'):
            status = deepcopy(original)
            if kind == 'boot': status['boot_id'] = 'boot-b'
            elif kind == 'generation': status['capabilities']['generation'] = 2
            elif kind == 'slot': status['state']['slot'] = 2
            else: status['state']['profile'] = 'Room B'
            with self.subTest(kind=kind), patch.object(device, 'status', return_value=status), patch.object(device, 'multi_command') as post:
                with self.assertRaisesRegex(DeviceError, 'đã thay đổi'):
                    device.execute(Command('temperature', 26), 'automatic-test', expected_target=expected)
                post.assert_not_called()


if __name__ == '__main__':
    unittest.main()
