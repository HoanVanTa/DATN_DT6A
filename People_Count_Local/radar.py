"""Track fresh LD2410C reports from the ESP32."""
import time


class RadarStream:
    MAX_GAP = 1.2

    def __init__(self):
        self.session = 0
        self.reset()

    def reset(self):
        self.frame = None
        self.received_at = None

    def ingest(self, packet, now=None):
        now = time.monotonic() if now is None else now
        boot = packet.get('boot_id')
        target, present = packet.get('target'), packet.get('present')
        if not isinstance(boot, str) or not boot or len(boot) > 64:
            return
        if any(type(packet.get(key)) is not int or not 0 <= packet[key] <= 0xffffffff
               for key in ('seq', 't_ms', 'revision')):
            return
        if 'target' not in packet or 'present' not in packet:
            return
        if target is not None and (type(target) is not int or not 0 <= target <= 3):
            return
        if present is not None and (type(present) is not bool or target is None or present != (target != 0)):
            return
        previous = self.frame
        same_boot = previous is not None and previous['boot_id'] == boot
        if same_boot and not 0 < (packet['seq'] - previous['seq']) % 2**32 < 2**31:
            return
        device_gap = (packet['t_ms'] - previous['t_ms']) % 2**32 if same_boot else 0
        if not same_boot or now - self.received_at > self.MAX_GAP or device_gap > self.MAX_GAP * 1000:
            self.session += 1
        self.frame = {key: packet[key] for key in ('boot_id', 'seq', 't_ms', 'revision', 'target', 'present')}
        for key, bit in (('moving', 1), ('stationary', 2)):
            details = packet.get(key)
            self.frame[key] = None
            if target and target & bit and isinstance(details, dict):
                distance, energy = details.get('distance_cm'), details.get('energy')
                if type(distance) is int and 0 < distance <= 65535 and type(energy) is int and 0 < energy <= 100:
                    self.frame[key] = {'distance_cm': distance, 'energy': energy}
        self.received_at = now

    def snapshot(self, now=None):
        now = time.monotonic() if now is None else now
        if self.frame is None:
            return {'status': 'waiting'}
        if now - self.received_at > self.MAX_GAP:
            return {'status': 'stale'}
        target, present = self.frame['target'], self.frame['present']
        if target is None:
            status = 'no_signal'
        elif present is None:
            status = 'settling'
        else:
            status = 'occupied' if present else 'clear'
        return {**self.frame, 'status': status, 'session': self.session}
