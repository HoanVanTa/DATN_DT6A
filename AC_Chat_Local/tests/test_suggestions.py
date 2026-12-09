import tempfile
import threading
import unittest
from http.server import ThreadingHTTPServer
from pathlib import Path
from unittest.mock import patch

from app import Controller
from commands import Command, parse
from conversation import guidance_for
from suggestions import propose
from test_chat import ClimateESP


class ProposalTests(unittest.TestCase):
    def test_existing_clear_commands_and_keyword_proposals(self):
        self.assertEqual(parse("chỉnh nhiệt độ 30"), Command("temperature", 30))
        self.assertEqual(parse("mở 21"), Command("temperature", 21))
        self.assertEqual(propose("chinh nhit do 24")[0][1], "Đặt 24 độ")
        self.assertEqual(len(propose("nóng quá")), 2)
        self.assertEqual(propose("tắc điều hòa")[0][1], "Tắt điều hòa")

    def test_no_partial_or_negated_command_proposals(self):
        for text in ("đừng tắt điều hòa", "không bật", "nếu nóng thì đặt 24", "đặt 24 và tắt",
                     "đặt 24 hay 26", "tắt sau 10 phút", "nhiệt độ -24", "nhiệt độ 24.5", "nhiet do 31"):
            with self.subTest(text=text): self.assertEqual(propose(text), [])

    def test_learning_instructions_follow_selected_start(self):
        for start in (25,26,27):
            data = guidance_for({"phase":"prepare", "learning_start_temperature":start})
            self.assertEqual(data["remote_setup"]["temperature"], start)
            self.assertIn(f"{start} → {start+1} → {start+2}", data["text"])
        self.assertEqual(guidance_for({"phase":"prepare"})["remote_setup"]["temperature"],25)


class ChoiceExecutionTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.server = ThreadingHTTPServer(("127.0.0.1",0), ClimateESP)
        self.server.commands, self.server.temp, self.server.power, self.server.behavior = [],26,True,"native"
        self.worker = threading.Thread(target=self.server.serve_forever,daemon=True);self.worker.start()
        self.controller = Controller(Path(self.tmp.name)/"config.json")
        self.controller.config.update(mode="hardware",device_url=f"http://127.0.0.1:{self.server.server_port}",api_key="test-key-12345678")

    def tearDown(self):
        self.server.shutdown();self.server.server_close();self.worker.join();self.tmp.cleanup()

    def offer(self):
        reply = self.controller.chat("chinh nhit do 24","unknown")
        self.assertFalse(reply["ok"])
        self.assertEqual(self.server.commands,[])
        return reply["suggestions"][0]

    def test_confirmation_sends_once_and_reuse_cannot_send_again(self):
        option=self.offer()
        first=self.controller.chat(option["text"],"chosen",suggestion_token=option["token"])
        self.assertTrue(first["ok"])
        self.assertEqual(first,self.controller.chat(option["text"],"chosen",suggestion_token=option["token"]))
        self.assertFalse(self.controller.chat(option["text"],"reuse",suggestion_token=option["token"])["ok"])
        self.assertEqual([(x["action"],x["value"]) for x in self.server.commands],[("temperature","24")])

    def test_changed_profile_cannot_receive_old_choice(self):
        option=self.offer();self.server.slot=1
        reply=self.controller.chat(option["text"],"changed",suggestion_token=option["token"])
        self.assertFalse(reply["ok"]);self.assertIn("hồ sơ đã thay đổi",reply["message"])
        self.assertEqual(self.server.commands,[])

    def test_expired_or_tampered_choice_cannot_send(self):
        option=self.offer();expiry=self.controller.command_choices[option["token"]][0]
        with patch("app.time.monotonic",return_value=expiry+1):
            self.assertFalse(self.controller.chat(option["text"],"expired",suggestion_token=option["token"])["ok"])
        self.controller.replies.clear();option=self.offer()
        self.assertFalse(self.controller.chat("Tắt điều hòa","tampered",suggestion_token=option["token"])["ok"])
        self.assertEqual(self.server.commands,[])

    def test_proposals_obey_profile_range_and_raw_combinations(self):
        self.server.capabilities={"backend":"native","temp_min":25,"temp_max":30,"fan_mask":1}
        self.assertEqual(self.controller.chat("nhit do 24","range")["suggestions"],[])
        fan=self.controller.chat("quạt giúp với","fan")
        self.assertEqual([x["text"] for x in fan["suggestions"]],["Quạt tự động"])
        self.server.capabilities={"backend":"raw","temp_min":17,"temp_max":30,"fan_mask":1,
                                  "raw_needs_carrier":False,"baseline":{"temperature":26,"fan":0},
                                  "states":[{"power":True,"temperature":26,"fan":0}]}
        self.assertEqual(self.controller.chat("nhit do 24","raw")["suggestions"],[])
        self.assertEqual(self.server.commands,[])

    def test_choices_keep_mode_and_room_temperature_explanations(self):
        auto=self.controller.chat("auto","auto")
        self.assertIn("Tự động theo số người",auto["message"])
        self.assertEqual(auto["suggestions"][0]["text"],"Quạt tự động")
        room=self.controller.chat("nhiệt độ phòng","room")
        self.assertIn("chưa có số đo nhiệt độ phòng",room["message"])
        self.assertEqual(room["suggestions"][0]["text"],"Trạng thái")
        self.assertEqual(self.server.commands,[])
