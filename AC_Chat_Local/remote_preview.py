"""Local rehearsal of the SmartIR profile wizard using a virtual remote."""
import uuid

from conversation import LEARNING_STEPS
from device import DeviceError, HttpDevice, Simulator


class RemotePreview(Simulator):
    TEMPERATURE_OFFSET = {'temp_up_1': 1, 'temp_up_2': 2, 'temp_down_1': 1, 'temp_down_2': 0}
    FAN_SETTING = {'fan_low': 1, 'fan_medium': 2, 'fan_high': 3, 'fan_auto': 0}
    STEPS = {
        ('remote_choice', 'remote_yes'): 'prepare',
        ('prepare', 'learn_ready'): 'on',
        ('fan_choice', 'learn_fans'): 'fan_low',
        ('fan_choice', 'learn_skip'): 'off',
    }

    def __init__(self):
        super().__init__(keep_setpoint=True)
        self.boot_id = 'preview-' + uuid.uuid4().hex
        self.state.update(slot=-1, profile=None)
        self.profiles = {}
        self.draft = None
        self.capture = {'sequence': 0}
        self.event = {'sequence': 0}
        self.transition('idle', 'READY')

    def transition(self, phase, code='LEARN_PROMPT', message=''):
        self.phase = phase
        self.event = {'sequence': self.event['sequence'] + 1, 'code': code, 'step': phase, 'message': message}
        if phase in self.TEMPERATURE_OFFSET:
            self.event['expected_temperature'] = self.draft['start_temperature'] + self.TEMPERATURE_OFFSET[phase]

    def status(self):
        profile = self.profiles.get(self.state['slot'])
        caps = {'backend': 'virtual', 'temp_min': 17, 'temp_max': 30, 'fan_mask': profile['fan_mask'],
                'generation': profile['generation']} if profile else None
        return {'firmware': 'smart-room-preview', 'boot_id': self.boot_id, 'simulated': True,
                'virtual_remote': True, 'state': dict(self.state), 'phase': self.phase,
                'configuring': self.draft is not None, 'storage_ready': True, 'capabilities': caps,
                'event': dict(self.event), 'capture': dict(self.capture), 'learning_fan': 0,
                'learning_start_temperature': self.draft['start_temperature'] if self.draft else 26}

    def request(self, path):
        if path != '/api/profiles':
            raise DeviceError('Chức năng này không có trong bản xem trước.')
        return {'profiles': [{key: row[key] for key in ('slot', 'name', 'selector', 'generation')}
                             for _, row in sorted(self.profiles.items())], 'simulated': True}

    def select(self, slot):
        profile = self.profiles[slot]
        self.state.update(slot=slot, profile=profile['name'], power=False,
                          temperature=profile['start_temperature'], fan_name='Auto')

    def multi_command(self, before, action, request_id, **fields):
        if fields['sequence'] != self.event['sequence']:
            raise DeviceError('Bước học đã thay đổi. Hãy xem hướng dẫn hiện tại.')
        message = 'Đã cập nhật bước học.'
        next_step = self.STEPS.get((self.phase, action))
        if action == 'setup_start' and self.draft is None:
            self.draft = {key: fields[key] for key in ('slot', 'name', 'selector', 'start_temperature')}
            self.draft['fan_mask'] = 1
            self.transition('remote_choice', 'REMOTE_CHOICE')
        elif action == 'remote_no' and self.phase == 'remote_choice':
            self.transition('remote_choice', 'VIRTUAL_REMOTE_REQUIRED', 'Chọn Có để học với tín hiệu mẫu.')
        elif next_step:
            if action == 'learn_fans':
                self.draft['fan_mask'] = 15
            self.transition(next_step)
        elif action == 'cancel_setup' and self.draft is not None:
            self.draft = None
            self.transition('idle', 'SETUP_CANCELLED')
        elif action in ('select', 'delete') and self.draft is None and fields['slot'] in self.profiles:
            slot = fields['slot']
            if action == 'select':
                self.select(slot)
                message = 'Đã chọn hồ sơ trong bản xem trước.'
            else:
                del self.profiles[slot]
                if self.state['slot'] == slot:
                    self.state.update(slot=-1, profile=None, power=None, temperature=None, fan_name=None)
                message = 'Đã xóa hồ sơ trong bản xem trước.'
            self.transition('idle', 'PROFILE_SELECTED' if action == 'select' else 'PROFILE_DELETED')
        else:
            raise DeviceError('Thao tác này chưa có ở bước hiện tại của bản xem trước.')
        return {'ok': True, 'request_id': request_id, 'boot_id': self.boot_id, 'message': message,
                'simulated': True, 'ir_sent': False}

    def virtual_press(self, expected):
        if (expected.get('boot_id') != self.boot_id or expected.get('phase') != self.phase or
                type(expected.get('sequence')) is not int or expected['sequence'] != self.event['sequence'] or
                type(expected.get('capture_sequence')) is not int or expected['capture_sequence'] != self.capture['sequence'] or
                self.phase not in LEARNING_STEPS):
            raise DeviceError('Phiên học đang ở bước khác. Hãy xem hướng dẫn hiện tại.')
        step = self.phase
        temperature = self.draft['start_temperature'] + self.TEMPERATURE_OFFSET.get(step, 0)
        self.capture = {'sequence': self.capture['sequence'] + 1, 'step': step, 'semantic': True,
                        'decoded': {'power': step != 'off', 'temperature': temperature, 'cool': True,
                                    'celsius': True, 'fan': self.FAN_SETTING.get(step, 0)}}
        next_step, _ = LEARNING_STEPS[step]
        if next_step is not None:
            self.transition(next_step, 'LEARN_FAN_CHOICE' if next_step == 'fan_choice' else 'LEARN_PROMPT')
            return
        slot = self.draft['slot']
        self.profiles[slot] = {**self.draft, 'generation': self.event['sequence'] + 1}
        self.draft = None
        self.select(slot)
        self.transition('idle', 'PROFILE_LEARNED_SAVED', 'Đã lưu hồ sơ từ tín hiệu mẫu.')

    def execute(self, command, request_id):
        if command.action in ('learn', 'cancel_learn'):
            raise DeviceError('Mở Tạo hồ sơ để học mã remote.')
        if command.action != 'test':
            if self.draft is not None or self.state['slot'] < 0:
                raise DeviceError('Hãy hoàn tất học mã remote và chọn hồ sơ trước khi điều khiển.')
            HttpDevice.validate_control(self.status(), command)
        result = super().execute(command, request_id)
        return {**result, 'boot_id': self.boot_id}
