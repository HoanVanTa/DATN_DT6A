"""Mounted sensor controls share AC Chat authentication, without using its IR lock."""
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app import Controller, make_server


class FakePeople:
    def __init__(self):
        self.calls = []

    def request(self, path, body=None):
        self.calls.append((path, body))
        if path == '/api/status':
            return 200, {'edge': {'quality': 'disconnected', 'in_view_count': None}}
        if path == '/api/ports':
            return 200, [{'port': 'COM9', 'description': 'Test board'}]
        if path in ('/api/connect', '/api/disconnect', '/api/calibrate') and body is not None:
            return 200, {'ok': True}
        return 404, {'error': 'Not found'}


class PeopleIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.server = make_server(0, Controller(Path(self.tmp.name) / 'config.json'))
        self.server.people = FakePeople()
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.url = f'http://127.0.0.1:{self.server.server_port}'

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.tmp.cleanup()

    def request(self, path, body=None, headers=None):
        request = Request(self.url + path, data=json.dumps(body).encode() if body is not None else None,
                          headers=headers or {})
        try:
            response = urlopen(request, timeout=3)
        except HTTPError as error:
            response = error
        with response:
            return response.status, response.headers, response.read()

    def test_mount_assets_and_relative_paths(self):
        code, headers, html = self.request('/people/')
        self.assertEqual(code, 200)
        self.assertIn(b'./app.js', html)
        self.assertIn("frame-ancestors 'self'", headers['Content-Security-Policy'])
        self.assertEqual(self.request('/people/app.js')[0], 200)
        self.assertEqual(self.request('/people/style.css')[0], 200)
        self.assertEqual(self.request('/people/../data/config.json')[0], 404)
        self.assertEqual(self.request('/people/api/command')[0], 404)

    def test_control_requires_token_and_same_origin(self):
        body = {'empty_confirmed': True}
        self.assertEqual(self.request('/people/api/calibrate', body)[0], 403)
        headers = {'X-Chat-Token': self.server.token, 'Origin': 'https://example.com'}
        self.assertEqual(self.request('/people/api/calibrate', body, headers)[0], 403)
        self.assertEqual(self.server.people.calls, [])
        headers['Origin'] = self.url
        self.assertEqual(self.request('/people/api/calibrate', body, headers)[0], 200)
        self.assertEqual(self.server.people.calls, [('/api/calibrate', body)])

    def test_sensor_status_does_not_wait_for_ir_controller(self):
        with self.server.controller.lock:
            code, _, payload = self.request('/people/api/status')
        self.assertEqual(code, 200)
        self.assertIsNone(json.loads(payload)['edge']['in_view_count'])
        self.assertEqual(self.request('/api/status')[0], 200)

    def test_unified_api_and_legacy_url_use_the_same_sensor_service(self):
        code, _, payload = self.request('/api/people/status')
        self.assertEqual(code, 200)
        self.assertEqual(payload, self.request('/people/api/status')[2])
        code, _, session = self.request('/api/people/session')
        self.assertEqual(code, 200)
        headers = {'X-Chat-Token': json.loads(session)['token'], 'Origin': self.url}
        self.assertEqual(self.request('/api/people/connect', {'port': 'COM9'}, headers)[0], 200)
        self.assertEqual(self.server.people.calls[-1], ('/api/connect', {'port': 'COM9'}))

    def test_automation_requires_token_origin_and_defaults_to_off(self):
        body = {'enabled': True}
        self.assertEqual(self.request('/api/automation', body)[0], 403)
        headers = {'X-Chat-Token': self.server.token, 'Origin': 'https://example.com'}
        self.assertEqual(self.request('/api/automation', body, headers)[0], 403)
        current = json.loads(self.request('/api/automation')[2])
        self.assertFalse(current['enabled'])
        headers['Origin'] = self.url
        code, _, result = self.request('/api/automation', {'policy': {'small_temp': 28}}, headers)
        self.assertEqual(code, 200)
        self.assertEqual(json.loads(result)['policy']['small_temp'], 28)
        self.assertFalse(json.loads(result)['enabled'])

    def test_room_question_is_grounded_without_a_control_command(self):
        headers = {'X-Chat-Token': self.server.token, 'Origin': self.url}
        code, _, payload = self.request('/api/chat', {'text': 'phòng có bao nhiêu người?', 'id': 'people-question'}, headers)
        self.assertEqual(code, 200)
        result = json.loads(payload)
        self.assertTrue(result['ok'])
        self.assertEqual(result['action'], 'people_status')
        self.assertIn('Chưa có kết nối', result['message'])
        self.assertIsNone(result['status']['state']['temperature'])


if __name__ == '__main__':
    unittest.main()
