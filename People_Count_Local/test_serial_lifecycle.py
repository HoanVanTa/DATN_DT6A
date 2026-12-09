"""Regression tests for releasing USB before upload; no hardware is opened."""
from contextlib import ExitStack
import json
import threading
import unittest
from types import SimpleNamespace
from unittest.mock import patch

if __package__:
    from . import people_server
else:
    import people_server


class FakeEngine:
    def __init__(self):
        self.frames = []
        self.lost = 0

    def configure(self, values):
        pass

    def link_lost(self):
        self.lost += 1

    def ingest(self, frame):
        self.frames.append(frame)


class ReaderStop:
    """Keep the real worker thread, with short, observable retry waits."""
    def __init__(self):
        self.event = threading.Event()
        self.condition = threading.Condition()
        self.waits = 0

    def set(self):
        self.event.set()

    def is_set(self):
        return self.event.is_set()

    def wait(self, timeout=None):
        with self.condition:
            self.waits += 1
            self.condition.notify_all()
        return self.event.wait(min(timeout, 0.02) if timeout is not None else None)

    def wait_for_cycles(self, cycles=3):
        with self.condition:
            target = self.waits + cycles
            return self.condition.wait_for(lambda: self.waits >= target, timeout=1)


class ThreadingProxy:
    def __init__(self, stop):
        self.stop = stop

    def Event(self):
        return self.stop

    def __getattr__(self, name):
        return getattr(threading, name)


class FakeSerial:
    def __init__(self, payload=b"", read_error=None, open_error=None):
        self.payload = payload
        self.read_error = read_error
        self.open_error = open_error
        self.open_entered = threading.Event()
        self.open_release = threading.Event()
        self.open_release.set()
        self.read_entered = threading.Event()
        self.read_release = threading.Event()
        self.read_release.set()
        self.closed = threading.Event()
        self.first_read = True

    @property
    def in_waiting(self):
        return len(self.payload) if self.first_read else 0

    def read(self, count):
        if self.first_read:
            self.first_read = False
            self.read_entered.set()
            if not self.read_release.wait(2):
                raise RuntimeError("Test did not release the pending serial read")
            if self.read_error:
                raise self.read_error
            if self.payload:
                return self.payload
        self.closed.wait(0.02)
        return b""

    def close(self):
        self.closed.set()


class SerialFactory:
    def __init__(self):
        self.connections = [FakeSerial(), FakeSerial()]
        self.calls = []

    def __call__(self, port, baudrate, **kwargs):
        index = len(self.calls)
        if index >= len(self.connections):
            self.connections.append(FakeSerial())
        connection = self.connections[index]
        self.calls.append((port, baudrate))
        connection.open_entered.set()
        if not connection.open_release.wait(2):
            raise RuntimeError("Test did not release the pending serial open")
        if connection.open_error:
            raise connection.open_error
        return connection

    def release_all(self):
        for connection in self.connections:
            connection.open_release.set()
            connection.read_release.set()


class SerialLifecycleTests(unittest.TestCase):
    def setUp(self):
        self.patches = ExitStack()
        self.addCleanup(self.patches.close)
        self.factory = SerialFactory()
        self.stop = ReaderStop()
        self.patches.enter_context(patch.object(people_server, "EdgeEngine", FakeEngine))
        self.patches.enter_context(patch.object(people_server, "threading", ThreadingProxy(self.stop)))
        self.patches.enter_context(patch.object(people_server.serial, "Serial", self.factory))
        self.patches.enter_context(patch.object(people_server.list_ports, "comports", return_value=[
            SimpleNamespace(device="COM9"),
        ]))
        self.app = people_server.PeopleApp()
        self.addCleanup(self.close_app)

    def close_app(self):
        self.factory.release_all()
        self.app.close()
        self.assertFalse(self.app.thread.is_alive(), "Serial reader did not stop")

    def wait(self, event, description):
        self.assertTrue(event.wait(1), description)

    def test_disconnect_closes_port_and_does_not_reacquire_it(self):
        connection = self.factory.connections[0]
        self.app.connect("COM9")
        self.wait(connection.read_entered, "Serial reader never started")

        self.app.disconnect()

        self.assertTrue(connection.closed.is_set())
        self.assertIsNone(self.app.handle)
        self.assertIsNone(self.app.port)
        self.assertFalse(self.app.connected)
        self.assertTrue(self.stop.wait_for_cycles(), "Reader did not revisit its idle/retry loop")
        self.assertEqual(self.factory.calls, [("COM9", 115200)])

    def test_disconnect_waits_for_inflight_open_and_returns_with_port_closed(self):
        connection = self.factory.connections[0]
        connection.open_release.clear()
        self.app.connect("COM9")
        self.wait(connection.open_entered, "Serial open never started")
        attempted, done = threading.Event(), threading.Event()
        errors = []

        def disconnect():
            attempted.set()
            try:
                self.app.disconnect()
            except Exception as error:
                errors.append(error)
            finally:
                done.set()

        disconnector = threading.Thread(target=disconnect, daemon=True)
        disconnector.start()
        self.wait(attempted, "Disconnect thread never started")
        try:
            self.assertFalse(done.wait(0.05), "Disconnect returned while a serial open was still pending")
        finally:
            connection.open_release.set()
        self.wait(done, "Disconnect did not finish after serial open completed")
        disconnector.join(timeout=1)
        self.assertEqual(errors, [])
        self.assertTrue(connection.closed.is_set())
        self.assertIsNone(self.app.handle)
        self.assertIsNone(self.app.port)
        self.assertFalse(self.app.connected)
        self.assertTrue(self.stop.wait_for_cycles())
        self.assertEqual(len(self.factory.calls), 1)

    def test_reconnect_same_port_discards_old_pending_frame(self):
        old = self.factory.connections[0]
        old.payload = json.dumps({"type": "tof_frame", "boot_id": "old-session"}).encode() + b"\n"
        old.read_release.clear()
        self.app.connect("COM9")
        self.wait(old.read_entered, "Old serial read never started")
        self.app.disconnect()
        self.app.connect("COM9")
        new_engine = self.app.engine

        old.read_release.set()
        self.wait(self.factory.connections[1].read_entered, "New serial session never started")

        self.assertEqual(new_engine.frames, [], "Old session contaminated the new session's engine")
        self.assertEqual(self.app.received, 0)
        self.assertIsNone(self.app.last_frame_received)
        self.assertTrue(self.app.connected)

    def test_reconnect_same_port_discards_old_pending_read_error(self):
        old, new = self.factory.connections
        old.read_error = people_server.serial.SerialException("old-session-read-failed")
        old.read_release.clear()
        new.open_release.clear()
        self.app.connect("COM9")
        self.wait(old.read_entered, "Old serial read never started")
        self.app.disconnect()
        self.app.connect("COM9")
        new_engine = self.app.engine

        old.read_release.set()
        self.wait(new.open_entered, "New serial session never attempted to open")
        try:
            self.assertNotIn("old-session-read-failed", self.app.error)
            self.assertEqual(new_engine.lost, 0, "Old read error invalidated the new engine")
        finally:
            new.open_release.set()
        self.wait(new.read_entered, "New serial session did not finish opening")

    def test_busy_port_error_explains_how_to_release_it(self):
        connection, retry = self.factory.connections
        retry.open_release.clear()
        connection.open_error = people_server.serial.SerialException(
            "could not open port 'COM9': PermissionError(13, 'Access is denied.', None, 5)")
        self.app.connect("COM9")
        self.wait(connection.open_entered, "Serial open never attempted")
        self.wait(retry.open_entered, "Reader never completed its failed attempt")
        try:
            self.assertIn("Serial Monitor", self.app.error)
            self.assertIn("COM9", self.app.error)
            self.assertFalse(self.app.connected)
        finally:
            retry.open_release.set()

    def test_startup_retries_when_configured_port_is_initially_absent(self):
        first, retry = self.factory.connections
        first.open_error = FileNotFoundError("COM9 is not attached")
        with patch.object(people_server.list_ports, "comports", return_value=[]):
            with self.assertRaises(ValueError):
                self.app.connect("COM9")
            self.app.connect("COM9", require_present=False)
            self.wait(retry.read_entered, "Reader did not retry the configured port")
        self.assertEqual(self.factory.calls, [("COM9", 115200), ("COM9", 115200)])
        self.assertTrue(self.app.connected)


if __name__ == "__main__":
    unittest.main()
