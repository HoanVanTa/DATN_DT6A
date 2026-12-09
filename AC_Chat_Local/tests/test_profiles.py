"""Deleting a profile requires the exact reviewed slot/name/generation."""
import copy
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app import Controller
from device import DeviceError, MULTI


class ProfileDevice:
    def __init__(self):
        self.rows = [{"slot": 0, "name": "12", "generation": 4},
                     {"slot": 1, "name": "NHA HOAN", "generation": 2}]
        self.calls = []
        self.busy = False
        self.sequence = 10
        self.slot = 1

    def status(self):
        return {"firmware": MULTI, "boot_id": "profile-boot", "phase": "on" if self.busy else "idle",
                "configuring": self.busy, "storage_ready": True,
                "state": {"slot": self.slot, "profile": "NHA HOAN", "temperature": None, "power": None},
                "event": {"sequence": self.sequence}}

    def request(self, path):
        assert path == "/api/profiles"
        return {"profiles": copy.deepcopy(self.rows)}

    def multi_command(self, before, action, request_id, **fields):
        if fields["sequence"] != self.sequence:
            raise DeviceError("Bước đã thay đổi.")
        assert action == "delete"
        row = next(row for row in self.rows if row["slot"] == fields["slot"])
        assert fields["name"] == row["name"] and fields["value"] == row["generation"]
        self.calls.append((action, fields))
        self.rows.remove(row)
        self.slot = -1
        self.sequence += 1
        return {"ok": True, "ir_sent": False, "message": "Đã xóa hồ sơ."}


class DeleteProfileTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.controller = Controller(Path(tmp.name) / "config.json")
        self.controller.config["mode"] = "hardware"
        self.device = ProfileDevice()
        self.controller.device = lambda: self.device
        self.body = {"action": "delete", "slot": 1, "name": "NHA HOAN", "generation": 2,
                     "confirm": True, "boot_id": "profile-boot", "sequence": 10}

    def test_exact_profile_removed_without_ir_or_other_profile_change(self):
        result = self.controller.setup(self.body)
        self.assertFalse(result["result"]["ir_sent"])
        self.assertEqual(self.device.rows, [{"slot": 0, "name": "12", "generation": 4}])
        self.assertEqual(len(self.device.calls), 1)
        with self.assertRaises(ValueError):
            self.controller.setup(self.body)
        self.assertEqual(len(self.device.calls), 1)

    def test_confirmation_identity_and_boot_required(self):
        for field, value in (("confirm", False), ("confirm", "true"), ("generation", True),
                             ("generation", 3), ("name", "12"), ("slot", True),
                             ("slot", 0), ("boot_id", "rebooted")):
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                self.controller.setup({**self.body, field: value})
        self.assertEqual(self.device.calls, [])

    def test_busy_or_changed_event_cannot_delete(self):
        self.device.busy = True
        with self.assertRaises(ValueError):
            self.controller.setup(self.body)
        self.device.busy = False
        self.device.sequence += 1
        with self.assertRaises(DeviceError):
            self.controller.setup(self.body)
        self.assertEqual(self.device.calls, [])


if __name__ == "__main__":
    unittest.main()
