"""Exercise the normal Wi-Fi sensor reader against a local ESP32 HTTP fixture."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
import threading
import time
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from people_service import PeopleService, room_occupancy


def frame(boot, seq, measured):
    return {
        'type': 'tof_frame', 'boot_id': boot, 'seq': seq, 't_ms': measured,
        'distance_mm': [2200] * 64, 'target_status': [5] * 64, 'nb_target_detected': [1] * 64,
    }


class PeopleWifiTests(unittest.TestCase):
    def setUp(self):
        self.stream = ('first-boot', 2)
        self.error = 0
        self.requests = []
        self.device_edge = None
        self.sr05 = False
        self.setup_requests = []
        self.key = 'test-only-sensor-key'
        test = self

        class SensorHandler(BaseHTTPRequestHandler):
            def do_GET(self):
                target = urlsplit(self.path)
                status = test.error or (401 if self.headers.get('X-AC-Key') != test.key else 200)
                if target.path != '/api/people':
                    status = 404
                after = int(parse_qs(target.query)['after'][0])
                test.requests.append(after)
                boot, seq = test.stream
                payload = {'message': 'API unavailable'}
                if status == 200:
                    payload = {
                        't_ms': 1200,
                        'sensor': {'type': 'sensor_status', 'boot_id': boot, 'ready': True},
                        'radar': {'type': 'radar_frame', 'boot_id': boot, 'seq': seq, 't_ms': 1200,
                                  'revision': 1, 'target': 2, 'present': True},
                        'frames': [frame(boot, i, 1200 - (seq - i) * 200)
                                   for i in range(max(1, seq - 1, after + 1), seq + 1)],
                    }
                    if test.device_edge is not None:
                        payload['sensor'].update(firmware='smartir-tof-s3-3', sample_hz=10)
                        payload['edge'] = test.device_edge
                    if test.sr05:
                        payload['sensor'].update(firmware='smartir-sr05-s3-1', model='sr05', sample_hz=10)
                        payload['frames'] = [{'type': 'sr05_frame', 'boot_id': old['boot_id'], 'seq': old['seq'],
                                              't_ms': old['t_ms'], 'a_mm': 425, 'b_mm': 860}
                                             for old in payload['frames']]
                self.send_response(status)
                self.end_headers()
                self.wfile.write(json.dumps(payload).encode())

            def do_POST(self):
                if self.path != '/api/people' or self.headers.get('X-AC-Key') != test.key:
                    self.send_error(401)
                    return
                form = parse_qs(self.rfile.read(int(self.headers['Content-Length'])).decode())
                test.setup_requests.append(form)
                if form['action'] == ['hand_test']:
                    test.device_edge.update(hand_test=form['mode'] == ['on'], room_count=0, room_valid=True)
                else:
                    test.device_edge = {**test.device_edge, 'room_count': int(form['number'][0]),
                                        'room_valid': True, 'room_revision': 1}
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b'{"ok":true}')

            def log_message(self, *_):
                pass

        self.http = ThreadingHTTPServer(('127.0.0.1', 0), SensorHandler)
        self.addCleanup(self.http.server_close)
        threading.Thread(target=self.http.serve_forever, daemon=True).start()
        self.addCleanup(self.http.shutdown)
        self.config = {'mode': 'hardware', 'api_key': self.key,
                       'device_url': f'http://127.0.0.1:{self.http.server_port}'}
        self.service = PeopleService(lambda: self.config)
        self.addCleanup(self.service.close)
        try:
            self.app = self.service.get_app()
        except ImportError as error:
            raise unittest.SkipTest('Run with People_Count_Local/.venv for sensor tests') from error

    def wait_for(self, predicate):
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            state = self.service.snapshot()
            if predicate(state):
                return state
            time.sleep(0.025)
        self.fail(f'Wi-Fi sensor condition not reached: {self.service.snapshot()}')

    def test_ordered_batch_without_usb_and_cursor_reset_after_reboot(self):
        with patch('People_Count_Local.people_server.serial.Serial') as serial_open:
            state = self.wait_for(lambda state: state['received_frames'] == 2 and 2 in self.requests)
            self.assertEqual(state['transport'], 'wifi')
            self.assertTrue(state['connected'])
            self.assertFalse(state['usb_connected'])
            self.assertIsNone(state['port'])
            self.assertEqual(state['edge']['frame']['seq'], 2)
            self.assertEqual(state['edge']['dropped_frames'], 0)
            self.assertEqual(state['radar']['status'], 'occupied')
            self.assertEqual(room_occupancy(state)['presence'], 'occupied')
            with self.app.lock:
                self.app.engine.room_valid = True
                self.app.engine.room_count = 1
            self.stream = ('second-boot', 1)
            state = self.wait_for(lambda state: state['edge']['frame']['boot_id'] == 'second-boot')
            self.assertEqual(state['edge']['frame']['seq'], 1)
            self.assertEqual(state['received_frames'], 3)
            self.assertFalse(state['edge']['room_valid'])
            self.assertEqual(state['radar']['boot_id'], 'second-boot')
            serial_open.assert_not_called()

    def test_unavailable_firmware_and_recovery(self):
        self.wait_for(lambda state: state['connected'])
        self.error = 404
        state = self.wait_for(lambda state: not state['connected'] and 'Nạp bản SmartIR' in state['error'])
        self.assertEqual(state['radar']['status'], 'waiting')
        self.assertIsNone(room_occupancy(state)['count'])
        self.error = 0
        self.wait_for(lambda state: state['connected'] and not state['error'])

    def test_sr05_reports_two_distances_and_accepts_initial_room_count(self):
        self.sr05 = True
        self.device_edge = {'quality': 'good', 'config': {'mode': 'doorway'}, 'events': [],
                            'room_count': None, 'room_valid': False, 'background_zones': 2,
                            'gate_clear': True, 'blocked_a': False, 'blocked_b': False}
        self.stream = ('sr05-boot', 1)
        state = self.wait_for(lambda s: (s['edge'].get('frame') or {}).get('type') == 'sr05_frame')
        self.assertEqual((state['edge']['frame']['a_mm'], state['edge']['frame']['b_mm']), (425, 860))
        self.assertEqual(self.service.request('/api/initialize', {'number': 1, 'confirmed': True}),
                         (200, {'ok': True}))
        self.stream = ('sr05-boot', 2)
        state = self.wait_for(lambda s: s['edge'].get('room_valid') and s['connected'])
        self.assertEqual(state['edge']['room_count'], 1)
        self.assertEqual(self.setup_requests[-1]['action'], ['initialize'])

    def test_hand_test_mode_keeps_real_radar_out_of_room_occupancy(self):
        self.sr05 = True
        self.device_edge = {'quality': 'good', 'config': {'mode': 'doorway'}, 'events': [],
                            'room_count': 0, 'room_valid': True, 'gate_clear': True, 'hand_test': False}
        self.stream = ('sr05-boot', 1)
        self.wait_for(lambda state: state['edge'].get('hand_test') is False and state['connected'])
        self.assertEqual(self.service.request('/api/hand-test', {'enabled': 'yes'})[0], 400)
        self.assertEqual(self.service.request('/api/hand-test', {'enabled': True}), (200, {'ok': True}))
        self.stream = ('sr05-boot', 2)
        state = self.wait_for(lambda state: state['edge'].get('hand_test') is True and state['connected'])
        self.assertEqual(state['radar']['status'], 'occupied')
        self.assertEqual(state['edge']['room_count'], 0)
        self.assertEqual(state['occupancy']['reason'], 'hand_test')
        self.assertIsNone(state['occupancy']['count'])
        self.assertEqual(self.setup_requests[-1], {'action': ['hand_test'], 'mode': ['on']})
        self.assertEqual(self.service.request('/api/hand-test', {'enabled': False}), (200, {'ok': True}))
        self.assertEqual(self.setup_requests[-1], {'action': ['hand_test'], 'mode': ['off']})

    def test_device_count_and_setup_survive_a_wifi_gap_without_serial(self):
        self.device_edge = {'quality': 'good', 'room_count': None, 'room_valid': False,
                            'config': {'mode': 'doorway'}, 'gate_clear': True, 'events': []}
        state = self.wait_for(lambda state: state['edge'].get('source') == 'esp32')
        self.assertEqual(state['edge']['fps'], 10)
        code, result = self.service.request('/api/initialize', {'number': 1, 'confirmed': True})
        self.assertEqual((code, result), (200, {'ok': True}))
        self.assertEqual(self.setup_requests, [{'action': ['initialize'], 'number': ['1']}])
        self.wait_for(lambda state: state['edge']['room_valid'])
        self.error = 503
        offline = self.wait_for(lambda state: not state['connected'])
        self.assertFalse(offline['edge']['room_valid'])
        self.assertIsNone(offline['occupancy']['count'])
        self.device_edge = {**self.device_edge, 'room_count': 2, 'entered': 1,
                            'events': [{'kind': 'in', 'id': 3, 't_ms': 1000, 'count': 2}]}
        self.stream = ('first-boot', 16)
        self.error = 0
        state = self.wait_for(lambda state: state['occupancy']['count'] == 2)
        self.assertEqual(state['edge']['entered'], 1)
        self.assertEqual(state['edge']['frame']['seq'], 16)
        self.assertLess(abs(state['edge']['events'][0]['time'] - time.time()), 2)
        self.assertFalse(state['usb_connected'])


if __name__ == '__main__':
    unittest.main()
