from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from app import Controller
from device import DeviceError


class RemotePreviewTests(unittest.TestCase):
    def setUp(self):
        data = TemporaryDirectory()
        self.addCleanup(data.cleanup)
        self.controller = Controller(Path(data.name) / 'config.json', demo=True)

    def setup(self, action, **fields):
        status = self.controller.status()
        return self.controller.setup({'action': action, 'boot_id': status['boot_id'],
                                      'sequence': status['event']['sequence'], **fields})

    def press_context(self):
        status = self.controller.status()
        return {'boot_id': status['boot_id'], 'phase': status['phase'],
                'sequence': status['event']['sequence'], 'capture_sequence': status['capture']['sequence']}

    def test_control_requires_a_saved_profile_and_acknowledgment_cannot_create_a_sample(self):
        result = self.controller.chat('Bật điều hòa', 'before')
        self.assertFalse(result['ok'])
        self.setup('setup_start', slot=0, selector='Funiki', name='Phòng khách', start_temperature=25)
        self.setup('remote_yes')
        self.setup('learn_ready')
        on = self.press_context()
        waiting = self.controller.chat('Đã bấm nút', 'waiting', press_context=on)
        self.assertFalse(waiting['result']['received'])
        self.assertEqual(waiting['status']['phase'], 'on')

        result = self.controller.virtual_press(on)
        self.assertTrue(result['press_feedback']['received'])
        self.assertEqual(result['capture']['decoded']['temperature'], 25)
        self.assertEqual(result['phase'], 'temp_up_1')
        with self.assertRaises(DeviceError):
            self.controller.virtual_press(on)

        for phase, temperature in (('temp_up_1', 26), ('temp_up_2', 27), ('temp_down_1', 26), ('temp_down_2', 25)):
            context = self.press_context()
            self.assertEqual(context['phase'], phase)
            self.assertEqual(self.controller.virtual_press(context)['capture']['decoded']['temperature'], temperature)
        self.setup('learn_skip')
        off = self.controller.virtual_press(self.press_context())
        self.assertEqual(off['event']['code'], 'PROFILE_LEARNED_SAVED')
        self.assertEqual(off['state']['profile'], 'Phòng khách')
        reply = self.controller.chat('Bật điều hòa', 'after')
        self.assertTrue(reply['ok'])
        self.assertFalse(reply['result']['ir_sent'])
        self.assertEqual(reply['status']['state']['temperature'], 25)

    def test_virtual_press_is_unavailable_outside_the_preview(self):
        regular = Controller(self.controller.config_path)
        with self.assertRaises(ValueError):
            regular.virtual_press({})
