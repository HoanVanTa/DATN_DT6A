import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
import urllib.error
import urllib.request
from urllib.parse import parse_qs

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app import Controller, make_server
from commands import Command, CommandError, parse
from device import DeviceError, DeviceTimeout, HttpDevice, Simulator, validate_url


class ParserTests(unittest.TestCase):
    def test_target_modifiers_and_related_requests(self):
        for text in ("chỉnh về nhiệt độ mức 28", "chỉnh về mức 28", "đặt mức nhiệt độ 28",
                     "đặt nhiệt độ điều hòa ở mức 28 độ", "cho máy lạnh về ngưỡng 28",
                     "giảm nhiệt độ xuống mức 28", "tăng lên mức nhiệt độ 28", "để máy lạnh 28 độ",
                     "tôi muốn chỉnh về nhiệt độ mức hai mươi tám", "mình muốn đặt 28",
                     "bạn ơi, chỉnh giúp tôi nhiệt độ về mức 28 nhé", "28 độ", "28°C",
                     "chỉnh nhiệt độ tới mức 28", "tăng tới 28 độ", "đặt nhiệt độ bằng 28",
                     "set temp 28", "bật chế độ làm mát ở 28 độ",
                     "bật điều hòa và đặt mức 28", "mở máy lạnh rồi chỉnh nhiệt độ về mức 28"):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command("temperature", 28))
        for text, action, value in (("giảm bớt hai độ", "adjust_temperature", -2),
                                    ("tăng nhiệt độ thêm 2 độ", "adjust_temperature", 2),
                                    ("cho mát hơn 2 độ", "adjust_temperature", -2),
                                    ("bật nguồn điều hòa", "power", True), ("bật lại máy lạnh", "power", True),
                                    ("tắt nguồn điều hòa", "power", False), ("dừng máy lạnh", "power", False),
                                    ("power off", "power", False), ("power on", "power", True),
                                    ("chỉnh tốc độ quạt về mức vừa", "fan", 2), ("quạt số 1", "fan", 1),
                                    ("tăng quạt lên cao", "fan", 3)):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command(action, value))

    def test_absolute_target_phrases_and_courtesy_words(self):
        for text in ("Chỉnh về nhiệt độ 18", "chỉnh về 18 độ", "điều chỉnh nhiệt độ xuống 18°C",
                     "hạ xuống 18", "giảm nhiệt độ còn 18 độ", "giảm xuống 18 độ", "xuống 18",
                     "cho điều hòa xuống 18", "đưa máy lạnh về 18 độ", "bật điều hòa ở 18 độ",
                     "từ 26 xuống 18", "đang ở 26 độ, muốn xuống 18 đi", "đang 26 chỉnh xuống 18",
                     "chinh ve nhiet do 18", "đặt mười tám độ", "chỉnh về nhiệt độ mười tám",
                     "Bạn hãy chỉnh giúp tôi về nhiệt độ 18 nhé", "cho tôi chỉnh về 18 với",
                     "vui lòng đặt 18℃", "giúp tôi giảm xuống 18 độ"):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command("temperature", 18))
        self.assertEqual(parse("tăng lên hai mươi bảy độ"), Command("temperature", 27))
        self.assertEqual(parse("đặt hai mươi lăm độ"), Command("temperature", 25))

    def test_relative_changes_remain_distinct_from_targets(self):
        for text, delta in (("giảm 2 độ", -2), ("hạ nhiệt độ hai độ nhé", -2),
                            ("tăng một độ", 1), ("tăng giúp tôi 5 độ", 5), ("giảm", -1)):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command("adjust_temperature", delta))

    def test_fan_auto_is_distinct_from_automatic_occupancy_control(self):
        for text, fan in (("quạt auto", 0), ("chỉnh quạt về tự động", 0),
                          ("đặt tốc độ quạt vừa", 2), ("cho quạt mạnh", 3), ("quạt nhẹ nhé", 1)):
            with self.subTest(text=text):
                self.assertEqual(parse(text), Command("fan", fan))
        for text in ("auto", "manual", "manua", "bật chế độ tự động", "chuyển sang chế độ manual"):
            with self.subTest(text=text), self.assertRaisesRegex(CommandError, "Tự động theo số người"):
                parse(text)

    def test_natural_phrases_do_not_bypass_negation_questions_or_limits(self):
        for text in ("đừng chỉnh về nhiệt độ 18", "không giảm xuống 18", "đặt 18 hay 26",
                     "chỉnh về 18 rồi tắt", "nếu nóng thì giảm xuống 18", "chỉnh về 18 được không",
                     "bạn có thể chỉnh về 18 không", "đang ở 26 độ", "chỉnh về -18", "giảm xuống 18.5",
                     "giảm xuống 31", "đặt mười lăm độ", "tăng sáu độ", "quạt auto rồi tắt"):
            with self.subTest(text=text), self.assertRaises(CommandError):
                parse(text)
        with self.assertRaisesRegex(CommandError, "bao nhiêu độ"):
            parse("nóng quá")

    def test_vietnamese_and_ascii(self):
        cases = {"Bật điều hòa": Command("power", True), "tat may lanh": Command("power", False),
                 "đặt 26 độ": Command("temperature", 26), "đặt điều hòa 26 độ": Command("temperature", 26),
                 "bật điều hòa 26 độ": Command("temperature", 26), "chỉnh nhiệt độ 25°C": Command("temperature", 25),
                 "tăng nhiệt độ 2 độ": Command("adjust_temperature", 2), "giảm 1 độ": Command("adjust_temperature", -1),
                 "giảm": Command("adjust_temperature", -1), "Trạng thái?": Command("status"),
                 "học 26 độ": Command("learn", "cool_26"), "học tắt": Command("learn", "off"),
                 "hủy học": Command("cancel_learn"), "xin chào": Command("help")}
        for text, expected in cases.items():
            with self.subTest(text=text): self.assertEqual(parse(text), expected)

    def test_negation_questions_multiple_and_invalid_values_do_not_execute(self):
        for text in ("đừng tắt điều hòa", "không bật", "bật và tắt", "đặt 26 rồi tắt", "bật điều hòa được không",
                     "đặt 15 độ", "đặt 31 độ", "đặt 26.5 độ", "giảm 0 độ", "tăng 6 độ", "26", "", None,
                     "x" * 301, "<script>alert(1)</script>"):
            with self.subTest(text=text), self.assertRaises(CommandError): parse(text)


class ControllerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.controller = Controller(Path(self.temporary.name) / "config.json")

    def tearDown(self): self.temporary.cleanup()

    def test_unknown_target_requires_absolute_temperature(self):
        reply = self.controller.chat("giảm 1 độ", "one")
        self.assertFalse(reply["ok"])
        self.assertIsNone(reply["status"]["state"]["temperature"])

    def test_duplicate_message_executes_once(self):
        self.controller.chat("đặt 26 độ", "one")
        first = self.controller.chat("giảm 1 độ", "two")
        second = self.controller.chat("giảm 1 độ", "two")
        self.assertEqual(first, second)
        self.assertEqual(self.controller.status()["state"]["temperature"], 25)
        with self.assertRaises(ValueError): self.controller.chat("tắt", "two")

    def test_bad_command_does_not_change_state(self):
        self.controller.chat("đặt 26 độ", "one")
        self.controller.chat("đừng tắt điều hòa", "two")
        self.assertTrue(self.controller.status()["state"]["power"])

    def test_limits_and_no_false_physical_confirmation(self):
        self.controller.chat("đặt 16 độ", "one")
        self.assertFalse(self.controller.chat("giảm 1 độ", "two")["ok"])
        reply = self.controller.chat("tắt", "three")
        self.assertFalse(reply["result"]["ir_sent"])
        self.assertIn("Mô phỏng", reply["message"])

    def test_power_on_does_not_invent_a_temperature_from_raw_frame(self):
        self.controller.chat("đặt 26 độ", "one")
        self.controller.chat("bật", "two")
        self.assertIsNone(self.controller.status()["state"]["temperature"])
        self.assertFalse(self.controller.chat("giảm 1 độ", "three")["ok"])

    def test_learning_does_not_claim_saved_before_settling(self):
        reply = self.controller.chat("học 26 độ", "one")
        self.assertEqual(reply["result"]["status"], "learning")
        self.assertNotIn("cool_26", reply["status"]["state"]["learned_slots"])
        self.assertFalse(self.controller.chat("bật", "two")["ok"])
        self.controller.simulator.due = 0
        self.assertIn("cool_26", self.controller.status()["state"]["learned_slots"])

    def test_configuration_persists_and_hides_key(self):
        config = {"mode": "hardware", "device_url": "http://127.0.0.1:1", "api_key": "a" * 32}
        with patch("app.HttpDevice") as device:
            device.return_value.status.return_value = {"state": {}, "firmware": "test"}
            reply = self.controller.configure(config)
            self.assertTrue(reply["online"])
            self.assertNotIn("api_key", reply["config"])
            self.controller.configure({**config, "api_key": None})
            device.assert_called_with(config["device_url"], config["api_key"])
            device.return_value.status.side_effect = DeviceTimeout("ESP32 chưa phản hồi.")
            with self.assertRaises(DeviceTimeout):
                self.controller.configure({**config, "device_url": "http://127.0.0.1:2", "api_key": "b" * 32})
        loaded = Controller(self.controller.config_path)
        self.assertEqual(loaded.config["api_key"], "a" * 32)
        self.assertEqual(loaded.config["device_url"], config["device_url"])
        self.assertEqual(self.controller.config, loaded.config)

    def test_url_boundary(self):
        self.assertEqual(validate_url("http://192.168.1.10/"), "http://192.168.1.10")
        for url in ("https://192.168.1.10", "http://8.8.8.8", "http://0.0.0.0", "http://192.168.1.1/api",
                    "http://user:pass@192.168.1.1", "http://localhost", "http://192.168.1.1:99999"):
            with self.subTest(url=url), self.assertRaises(ValueError): validate_url(url)


class FakeESP(BaseHTTPRequestHandler):
    def log_message(self, *args): pass

    def reply(self, body, code=200):
        data = json.dumps(body).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data))); self.end_headers(); self.wfile.write(data)

    def do_GET(self):
        if self.headers.get("X-AC-Key") != "test-key-12345678": return self.reply({"message": "Wrong key"}, 401)
        self.reply({"firmware": "ac-chat-1" if self.server.behavior == "old_firmware" else "iot-ir-ac-hybrid-chat-1",
                    "boot_id": "boot-1", "state": {"temperature": 26, "power": True, "paired": True, "profile": "semantic"}})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        self.server.commands.append(body)
        if self.server.behavior == "disconnect":
            self.connection.close(); return
        self.reply({"ok": self.server.behavior != "reject", "message": "No learned code",
                    "status": "sent" if self.server.behavior != "queued" else "queued",
                    "request_id": body["request_id"] if self.server.behavior != "mismatch" else "other",
                    "boot_id": body["boot_id"] if self.server.behavior != "reboot" else "boot-2",
                    "ir_sent": self.server.behavior != "no_ir"})


class TransportTests(unittest.TestCase):
    def setUp(self):
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), FakeESP)
        self.server.commands = []; self.server.behavior = "normal"
        self.worker = threading.Thread(target=self.server.serve_forever, daemon=True); self.worker.start()
        self.device = HttpDevice(f"http://127.0.0.1:{self.server.server_port}", "test-key-12345678", timeout=.5)

    def tearDown(self):
        self.server.shutdown(); self.server.server_close(); self.worker.join()

    def test_roundtrip_and_correlation(self):
        reply = self.device.execute(Command("temperature", 26), "chat-test")
        self.assertEqual(reply["status"], "sent")
        self.assertEqual(self.server.commands[0], {"action": "temperature", "value": 26, "request_id": "chat-test", "boot_id": "boot-1"})

    def test_rejected_uncorrelated_reboot_and_queued_are_not_success(self):
        for behavior in ("reject", "mismatch", "reboot", "queued", "no_ir"):
            self.server.behavior = behavior
            with self.subTest(behavior=behavior), self.assertRaises(DeviceError):
                self.device.execute(Command("power", False), "chat-test")

    def test_disconnect_is_never_retried(self):
        self.server.behavior = "disconnect"
        with self.assertRaisesRegex(DeviceError, "có thể đã được thực hiện"):
            self.device.execute(Command("power", False), "chat-test")
        self.assertEqual(len(self.server.commands), 1)

    def test_wrong_key_cannot_send(self):
        self.device.key = "wrong"
        with self.assertRaisesRegex(DeviceError, "Thông tin kết nối với thiết bị không khớp"):
            self.device.execute(Command("power", False), "chat-test")
        self.assertEqual(self.server.commands, [])

    def test_read_timeout_does_not_blame_key_or_claim_a_sent_command(self):
        with patch.object(self.device.opener, "open", side_effect=urllib.error.URLError(TimeoutError())) as opened:
            with self.assertRaises(DeviceTimeout) as caught:
                self.device.status()
        self.assertIn("chưa phản hồi kịp", str(caught.exception))
        self.assertNotIn("key", str(caught.exception))
        self.assertNotIn("đã được thực hiện", str(caught.exception))
        self.assertEqual(opened.call_count, 1)

    def test_learning_is_not_posted_to_working_hybrid_firmware(self):
        with self.assertRaises(DeviceError): self.device.execute(Command("learn", "cool_26"), "chat-learn")
        self.assertEqual(self.server.commands, [])

    def test_standalone_firmware_cannot_be_mistaken_for_hybrid(self):
        self.server.behavior = "old_firmware"
        with self.assertRaises(DeviceError): self.device.execute(Command("power", False), "chat-power")
        self.assertEqual(self.server.commands, [])


class ClimateESP(FakeESP):
    """An isolated native/RAW ESP endpoint, never the real device."""
    def do_GET(self):
        self.reply({"firmware": "smartir-multi-ac-chat-1", "boot_id": getattr(self.server, "boot_id", "climate-test"),
                    "phase": "idle", "configuring": False,
                    "state": {"temperature": self.server.temp, "power": self.server.power, "slot": getattr(self.server, "slot", 0), "profile": "12", "fan": 0},
                    "capabilities": getattr(self.server, "capabilities", None),
                    "event": {"sequence": 1}})

    def do_POST(self):
        assert self.headers["X-AC-Key"] == "test-key-12345678"
        fields = {k: v[0] for k, v in parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode()).items()}
        self.server.commands.append(fields)
        target = int(fields["value"])
        if fields["action"] == "adjust_temperature":
            target += self.server.temp
        ok = self.server.behavior != "raw_missing"
        if ok:
            self.server.temp, self.server.power = target, True
        self.reply({"ok": ok, "status": "sent" if ok else "updated", "ir_sent": ok,
                    "boot_id": fields["boot_id"], "request_id": fields["request_id"],
                    "message": "Chưa học đúng tổ hợp nhiệt độ/quạt này. RAW không tự ghép hay suy ra mã mới."})


class NaturalControlTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), ClimateESP)
        self.server.commands, self.server.temp, self.server.power, self.server.behavior = [], 26, True, "native"
        self.worker = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.worker.start()
        self.controller = Controller(Path(self.temporary.name) / "config.json")
        self.controller.config.update(mode="hardware", device_url=f"http://127.0.0.1:{self.server.server_port}",
                                      api_key="test-key-12345678")

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.worker.join()
        self.temporary.cleanup()

    def test_26_to_18_is_one_absolute_command_and_duplicate_executes_once(self):
        first = self.controller.chat("Chỉnh về nhiệt độ 18", "absolute")
        again = self.controller.chat("Chỉnh về nhiệt độ 18", "absolute")
        self.assertTrue(first["ok"])
        self.assertEqual(first, again)
        self.assertEqual(len(self.server.commands), 1)
        self.assertEqual((self.server.commands[0]["action"], self.server.commands[0]["value"]), ("temperature", "18"))
        self.assertEqual(first["status"]["state"]["temperature"], 18)
        self.assertIn("26°C về 18°C", first["message"])
        self.assertIn("yêu cầu BẬT làm mát", first["message"])

    def test_user_target_phrasing_17_then_23_encodes_two_absolute_requests(self):
        self.server.capabilities = {"backend":"native","temp_min":17,"temp_max":30,"fan_mask":15}
        first = self.controller.chat("tôi muốn giảm nhiệt độ 17", "target-17")
        second = self.controller.chat("đang ở 17 giờ chỉnh về 23", "target-23")
        self.assertTrue(first["ok"])
        self.assertEqual(first["status"]["state"]["temperature"],17)
        self.assertTrue(second["ok"])
        self.assertEqual(parse("chỉnh về 23"),Command("temperature",23))
        self.assertEqual(second["status"]["state"]["temperature"],23)
        self.assertEqual([(c["action"],c["value"]) for c in self.server.commands],
                         [("temperature","17"),("temperature","23")])
        self.assertIn("17°C về 23°C",second["message"])

    def test_relative_change_reports_target_from_esp_state(self):
        reply = self.controller.chat("giảm giúp tôi hai độ nhé", "relative")
        self.assertTrue(reply["ok"])
        self.assertEqual(reply["result"]["requested_temperature"], 24)
        self.assertIn("26°C về 24°C", reply["message"])
        self.assertEqual(self.server.commands[0]["action"], "adjust_temperature")

    def test_negation_questions_and_automatic_mode_send_no_commands(self):
        for index, text in enumerate(("đừng chỉnh về 18", "chỉnh về 18 được không", "auto", "manual", "nóng quá")):
            with self.subTest(text=text):
                self.assertFalse(self.controller.chat(text, str(index))["ok"])
        self.assertEqual(self.server.commands, [])

    def test_raw_missing_combination_never_claims_success_or_retries(self):
        self.server.behavior = "raw_missing"
        reply = self.controller.chat("giảm xuống 18 độ", "raw")
        self.assertFalse(reply["ok"])
        self.assertIn("Chưa học đúng tổ hợp", reply["message"])
        self.assertEqual(len(self.server.commands), 1)
        self.assertEqual(self.server.temp, 26)

    def test_profile_temperature_and_fan_limits_preflight_without_ir(self):
        self.server.capabilities = {"backend": "native", "temp_min": 18, "temp_max": 30, "fan_mask": 1}
        reply = self.controller.chat("chỉnh về mức 17", "native-limit")
        self.assertFalse(reply["ok"])
        self.assertIn("18 đến 30", reply["message"])
        reply = self.controller.chat("quạt vừa", "fan-limit")
        self.assertFalse(reply["ok"])
        self.assertIn("Auto", reply["message"])
        self.assertEqual(self.server.commands, [])
        self.assertTrue(self.controller.chat("chỉnh về nhiệt độ mức 28", "native-valid")["ok"])
        self.assertEqual(len(self.server.commands), 1)

    def test_raw_exposes_only_learned_combinations_and_off_is_not_a_toggle_guess(self):
        self.server.capabilities = {"backend": "raw", "temp_min": 17, "temp_max": 30, "fan_mask": 1,
                                    "raw_needs_carrier": False, "automatic_retries": False,
                                    "baseline": {"temperature": 25, "fan": 0},
                                    "states": [{"power": True, "temperature": t, "fan": 0} for t in (25,26,27)]}
        reply = self.controller.chat("chỉnh về mức 18", "raw-preflight")
        self.assertFalse(reply["ok"])
        self.assertIn("RAW chỉ phát lại tổ hợp đã học", reply["message"])
        self.assertIn("26°C/quạt Auto", reply["message"])
        self.assertEqual(self.server.commands, [])
        self.assertTrue(self.controller.chat("đặt 26 độ", "raw-valid")["ok"])
        caps=self.server.capabilities
        before={"state":{"temperature":26,"fan":0},"capabilities":caps}
        with self.assertRaises(DeviceError): HttpDevice.validate_control(before, Command("power",False))
        caps["states"].append({"power":False,"temperature":25,"fan":0})
        HttpDevice.validate_control(before, Command("power",False))
        caps["raw_needs_carrier"]=True
        with self.assertRaisesRegex(DeviceError,"sóng mang"):
            HttpDevice.validate_control(before, Command("temperature",26))


class HttpServerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.server = make_server(0, Controller(Path(self.temporary.name) / "config.json"))
        self.worker = threading.Thread(target=self.server.serve_forever, daemon=True); self.worker.start()
        self.base = f"http://127.0.0.1:{self.server.server_port}"

    def tearDown(self):
        self.server.shutdown(); self.server.server_close(); self.worker.join(); self.temporary.cleanup()

    def test_chat_requires_session_and_returns_utf8(self):
        data = json.dumps({"text": "đặt 26 độ", "id": "web-1"}).encode()
        request = urllib.request.Request(self.base + "/api/chat", data=data)
        with self.assertRaises(urllib.error.HTTPError) as error: urllib.request.urlopen(request)
        self.assertEqual(error.exception.code, 403)
        error.exception.close()
        request.add_header("X-Chat-Token", self.server.token)
        with urllib.request.urlopen(request) as response:
            reply = json.load(response)
        self.assertTrue(reply["ok"])
        self.assertEqual(reply["status"]["state"]["temperature"], 26)

    def test_second_server_cannot_share_the_port(self):
        with self.assertRaises(OSError): make_server(self.server.server_port, self.server.controller)

    def test_foreign_origin_is_rejected(self):
        request = urllib.request.Request(self.base + "/api/chat", data=b'{}', headers={
            "X-Chat-Token": self.server.token, "Origin": "http://another.example"})
        with self.assertRaises(urllib.error.HTTPError) as error: urllib.request.urlopen(request)
        self.assertEqual(error.exception.code, 403)
        error.exception.close()

    def test_config_not_served_as_file(self):
        for path in ("/data/config.json", "/../app.py"):
            with self.assertRaises(urllib.error.HTTPError) as error: urllib.request.urlopen(self.base + path)
            self.assertEqual(error.exception.code, 404)
            error.exception.close()

    def test_status_rejects_malformed_learning_context(self):
        for query in ("phase=on", "boot_id=x&phase=wrong&sequence=1", "boot_id=x&phase=on&sequence=-1",
                      "boot_id=x&phase=on&sequence=1&capture_sequence=bad"):
            with self.subTest(query=query), self.assertRaises(urllib.error.HTTPError) as caught:
                urllib.request.urlopen(self.base + "/api/status?" + query)
            self.assertEqual(caught.exception.code, 400)
            caught.exception.close()


if __name__ == "__main__": unittest.main()
