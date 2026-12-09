"""Exercise the authenticated HTTP entry points with a temporary account store."""
import http.client
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app import Controller, make_server
from web_auth import SESSION_SECONDS, WebAuth


class WebSecurityTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.now = 0
        self.auth = WebAuth(self.root / "web_auth.sqlite3", clock=lambda: self.now)
        self.server = make_server(0, Controller(self.root / "config.json"), auth=self.auth)
        self.worker = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.worker.start()
        self.origin = f"http://127.0.0.1:{self.server.server_port}"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.worker.join()
        self.tmp.cleanup()

    def request(self, path, body=None, cookie="", csrf="", origin=None):
        headers = {"Cookie": cookie}
        if body is not None:
            headers.update({"Origin": self.origin if origin is None else origin,
                            "Content-Type": "application/json", "X-Chat-Token": csrf})
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        try:
            connection.request("GET" if body is None else "POST", path,
                               json.dumps(body) if body is not None else None, headers)
            with connection.getresponse() as response:
                data = response.read()
                content = json.loads(data) if data and "application/json" in response.getheader("Content-Type", "") else data
                return response.status, dict(response.getheaders()), content
        finally:
            connection.close()

    def login(self, name="owner", setup=False):
        path = "/api/auth/setup" if setup else "/api/auth/login"
        status, headers, _ = self.request(path, {"username": name, "password": "test-password-long-enough"})
        self.assertEqual(status, 200)
        cookie = headers["Set-Cookie"]
        self.assertIn("HttpOnly", cookie)
        self.assertIn("SameSite=Strict", cookie)
        header_value = cookie.split(";", 1)[0]
        status, _, session = self.request("/api/session", cookie=header_value)
        self.assertEqual(status, 200)
        return header_value, session["token"]

    def test_first_setup_and_api_access(self):
        self.assertEqual(self.request("/")[1]["Location"], "/login")
        self.assertEqual(self.request("/login")[0], 200)
        self.assertTrue(self.request("/api/auth/bootstrap")[2]["setup"])
        for path in ("/api/status", "/api/people/status", "/api/people/session",
                     "/people/api/status", "/people/api/session", "/api/automation/history.csv"):
            with self.subTest(path=path):
                self.assertEqual(self.request(path)[0], 401)
        body = {"username": "owner", "password": "test-password-long-enough"}
        self.assertEqual(self.request("/api/auth/setup", body, origin="http://foreign.test")[0], 403)
        cookie, token = self.login(setup=True)
        self.assertFalse(self.request("/api/auth/bootstrap")[2]["setup"])
        self.assertEqual(self.request("/api/auth/setup", body)[0], 403)
        self.assertEqual(self.request("/api/status", cookie=cookie)[0], 200)
        self.assertEqual(self.request("/people/api/session", cookie=cookie)[2]["token"], token)

    def test_permissions_csrf_logout_and_audit(self):
        owner, owner_csrf = self.login(setup=True)
        for name, role in (("reader", "viewer"), ("controller", "operator")):
            self.assertEqual(self.request("/api/auth/accounts", {
                "username": name, "password": "test-password-long-enough", "role": role,
            }, owner, owner_csrf)[0], 201)
        viewer, viewer_csrf = self.login("reader")
        operator, operator_csrf = self.login("controller")
        command = {"text": "đặt 26 độ", "id": "security-test"}
        self.assertEqual(self.request("/api/status", cookie=viewer)[0], 200)
        self.assertEqual(self.request("/api/chat", command, viewer, viewer_csrf)[0], 403)
        self.assertEqual(self.request("/api/people/initialize", {}, viewer, viewer_csrf)[0], 403)
        self.assertEqual(self.request("/api/config", {"mode": "simulation"}, operator, operator_csrf)[0], 403)
        self.assertEqual(self.request("/api/auth/audit", cookie=operator)[0], 403)
        self.assertEqual(self.request("/api/chat", command, operator, owner_csrf)[0], 403)
        self.assertEqual(self.request("/api/chat", command, operator, operator_csrf, origin="http://foreign.test")[0], 403)
        self.assertTrue(self.request("/api/chat", command, operator, operator_csrf)[2]["ok"])
        self.assertEqual(self.request("/api/auth/logout", {}, operator, operator_csrf)[0], 200)
        self.assertEqual(self.request("/api/status", cookie=operator)[0], 401)
        events = self.request("/api/auth/audit", cookie=owner)[2]["events"]
        self.assertTrue(any(event["event"].startswith("Chat:") and event["username"] == "controller" for event in events))
        self.assertNotIn("test-password-long-enough", json.dumps(events))

    def test_expiration_and_rate_limit(self):
        cookie, _ = self.login(setup=True)
        self.now += SESSION_SECONDS
        self.assertEqual(self.request("/api/status", cookie=cookie)[0], 401)
        body = {"username": "owner", "password": "wrong-password-for-test"}
        for _ in range(5):
            self.assertEqual(self.request("/api/auth/login", body)[0], 401)
        self.assertEqual(self.request("/api/auth/login", body)[0], 429)

    def test_plain_lan_listener_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "HTTPS"):
            make_server(0, bind="192.168.1.20", auth=self.auth)


if __name__ == "__main__":
    unittest.main()
