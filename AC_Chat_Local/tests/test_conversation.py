import copy
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import DEFAULT, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app import Controller
from device import DeviceTimeout, MULTI
from conversation import LEARNING_STEPS, check_remote_press, guidance_for


class GuidedDevice:
    def __init__(self):
        self.phase = "remote_choice"
        self.sequence = 1
        self.calls = []
        self.event = {}

    def status(self):
        return {"firmware": MULTI, "boot_id": "test-boot", "phase": self.phase,
                "configuring": self.phase != "idle", "storage_ready": True,
                "event": {"sequence": self.sequence, "message": "Chờ mẫu IR đúng.", **self.event},
                "state": {"slot": 0, "temperature": 25, "power": False}}

    def multi_command(self, before, action, request_id, **fields):
        if fields["sequence"] != self.sequence:
            raise ValueError("Bước đã đổi.")
        self.calls.append(action)
        self.phase = {"setup_start": "remote_choice", "remote_yes": "prepare", "remote_no": "discover_ready",
                      "learn_ready": "on", "learn_fans": "fan_low", "learn_skip": "off",
                      "discover_yes": "idle", "discover_no": "discover_try",
                      "cancel_setup": "idle"}.get(action, self.phase)
        self.sequence += 1
        return {"ok": True, "status": "updated", "message": "Đã chuyển bước.",
                "ir_sent": False, "boot_id": "test-boot", "request_id": request_id}


class ConversationTests(unittest.TestCase):
    def test_decoded_baseline_fan_is_used_for_temperature_learning(self):
        for fan, label in enumerate(("AUTO", "THẤP", "VỪA", "CAO")):
            status = {"phase": "temp_up_1", "learning_start_temperature": 26, "learning_fan": fan,
                      "event": {"step": "temp_up_1", "expected_temperature": 27},
                      "capture": {"semantic": True, "decoded": {"power": True, "cool": True,
                          "temperature": 26, "celsius": True, "fan": fan}}}
            guide = guidance_for(status)
            self.assertEqual(guide["remote_setup"]["fan"], label)
            self.assertIn("quạt " + label, guide["text"])
            self.assertIn("26°C", guide["observed"])

    def test_corrupt_daikin_does_not_offer_unsafe_raw_acceptance(self):
        status = {"phase": "on", "event": {"step": "on", "code": "LEARN_REJECTED",
                  "message": "Chưa nhận đúng mẫu: invalid_frame."}}
        self.assertIn("checksum", guidance_for(status)["hint"])

    def test_raw_confirmation_discloses_exact_label_and_limitation(self):
        status = {"phase": "learn_raw", "learning_start_temperature": 26, "learning_expected_fan": 0,
                  "event": {"step": "on", "expected_temperature": 26}}
        text = guidance_for(status)["text"]
        for phrase in ("26°C", "quạt AUTO", "BẬT", "chưa thể tạo lệnh cho mọi nhiệt độ"):
            self.assertIn(phrase, text)

    def test_partial_daikin_frame_requests_retry_without_raw_confirmation(self):
        status={"phase":"on","learning_start_temperature":26,
                "event":{"code":"LEARN_REJECTED","step":"on","message":"Chưa nhận đúng mẫu: incomplete_frame."}}
        hint=guidance_for(status)["hint"]
        self.assertIn("chưa thu đủ",hint)
        self.assertIn("chưa nhận làm mẫu RAW",hint)
        self.assertIn("COOL",hint)
        self.assertIn("TIMER",hint)

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.controller = Controller(Path(self.tmp.name) / "config.json")
        self.controller.config["mode"] = "hardware"
        self.device = GuidedDevice()
        self.controller.device = lambda: self.device

    def context(self):
        return {"boot_id": "test-boot", "phase": self.device.phase, "sequence": self.device.sequence}

    def test_setup_retries_only_the_preflight_read(self):
        self.device.phase = "idle"
        body = {**self.context(), "action": "setup_start", "slot": 1, "selector": "auto",
                "name": "Phòng khách", "start_temperature": 25}
        with patch.object(self.device, "status", wraps=self.device.status,
                          side_effect=[DeviceTimeout("timed out"), DEFAULT, DEFAULT]) as read:
            result = self.controller.setup(body)
        self.assertEqual(read.call_count, 3)  # Failed preflight, successful preflight, refresh.
        self.assertEqual(self.device.calls, ["setup_start"])
        self.assertEqual(result["status"]["phase"], "remote_choice")

    def test_setup_stops_when_both_preflight_reads_time_out(self):
        with patch.object(self.device, "status", side_effect=DeviceTimeout("timed out")) as read:
            with self.assertRaisesRegex(DeviceTimeout, "Bước thiết lập chưa được gửi"):
                self.controller.setup({**self.context(), "action": "remote_yes"})
        self.assertEqual(read.call_count, 2)
        self.assertEqual(self.device.calls, [])

    def test_setup_does_not_repeat_a_command_when_its_reply_times_out(self):
        with patch.object(self.device, "multi_command", side_effect=DeviceTimeout("timed out")) as send:
            with self.assertRaises(DeviceTimeout):
                self.controller.setup({**self.context(), "action": "remote_yes"})
        send.assert_called_once()

    def test_reported_power_resynchronizes_without_sending_or_automatic_retry(self):
        self.device.phase = "idle"
        self.device.event = {"code": "previous_power_unknown"}
        context = self.context()
        first = self.controller.chat("Máy đang bật", "sync", context)
        self.assertTrue(first["ok"])
        self.assertEqual(first["action"], "sync_on")
        self.assertFalse(first["result"]["ir_sent"])
        self.assertEqual(self.controller.chat("Máy đang bật", "sync", context), first)
        self.assertEqual(self.device.calls, ["sync_on"])
        reply = self.controller.chat("máy chưa tắt", "missed", self.context())
        self.assertTrue(reply["ok"])
        self.assertEqual(reply["action"], "power_feedback")
        self.assertIn("không tự lặp POWER", reply["message"])
        self.assertEqual(self.device.calls, ["sync_on"])
        stale = self.controller.chat("Máy đang tắt", "stale", context)
        self.assertFalse(stale["ok"])
        self.assertEqual(self.device.calls, ["sync_on"])

    def test_yes_answers_remote_question_once(self):
        context = self.context()
        first = self.controller.chat("Có", "one", context)
        self.assertTrue(first["ok"])
        self.assertEqual(first["status"]["phase"], "prepare")
        self.assertIn("COOL", first["message"])
        duplicate = self.controller.chat("Có", "one", context)
        self.assertEqual(first, duplicate)
        self.assertEqual(self.device.calls, ["remote_yes"])

    def test_no_chooses_lost_remote(self):
        result = self.controller.chat("Tôi không còn remote", "one", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(self.device.calls, ["remote_no"])
        self.assertEqual(result["status"]["phase"], "discover_ready")

    def test_same_answer_uses_the_current_question(self):
        self.device.phase = "fan_choice"
        result = self.controller.chat("Có", "one", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(self.device.calls, ["learn_fans"])
        self.device.phase = "discover_feedback"
        result = self.controller.chat("Không", "two", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(self.device.calls[-1], "discover_no")

    def test_done_does_not_fabricate_a_received_ir_frame(self):
        self.device.phase = "temp_up_1"
        result = self.controller.chat("Xong", "one", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(result["status"]["phase"], "temp_up_1")
        self.assertEqual(self.device.calls, [])
        self.assertEqual(result["action"], "check_press")
        self.assertFalse(result["result"]["received"])
        self.assertFalse(result["result"]["continue_ui"])
        self.assertIn("chưa nhận được", result["message"])

    def test_press_checks_the_displayed_step_after_esp_has_advanced(self):
        self.device.phase = "on"
        expected = self.context()
        self.device.phase, self.device.sequence = "temp_up_1", 2
        result = self.controller.chat("Đã bấm nút", "pressed-on", self.context(), expected)
        self.assertTrue(result["ok"])
        self.assertEqual(result["action"], "check_press")
        self.assertTrue(result["result"]["received"])
        self.assertTrue(result["result"]["read_only"])
        self.assertIn("Đã thu được lệnh bật", result["message"])
        self.assertEqual(self.device.calls, [])
        self.assertEqual(self.controller.chat("Đã bấm nút", "pressed-on", self.context(), expected), result)

    def test_press_reports_rejected_capture_without_advancing(self):
        self.device.phase = "temp_down_1"
        self.device.event = {"code": "LEARN_REJECTED", "step": "temp_down_1"}
        result = self.controller.chat("Tôi đã bấm", "wrong-frame", self.context())
        self.assertEqual(result["result"]["outcome"], "rejected")
        self.assertFalse(result["result"]["continue_ui"])
        self.assertIn("chưa khớp", result["message"])
        self.assertEqual(self.device.calls, [])

    def test_bad_envelope_and_paused_capture_have_distinct_guidance(self):
        self.device.phase = "on"
        self.device.event = {"code": "LEARN_REJECTED", "step": "on",
                             "message": "Chưa nhận đúng mẫu: bad_envelope. Vẫn chờ bước on, nhiệt độ dự kiến 25°C."}
        result = self.controller.chat("Đã bấm nút", "bad-envelope", self.context())
        self.assertEqual(result["result"]["reason"], "bad_envelope")
        self.assertIn("chuỗi xung", result["message"])
        self.assertFalse(result["result"]["received"])
        diagnosed = self.device.status()
        diagnosed["capture"] = {"step": "on", "reason": "bad_envelope", "envelope_issue": "short_pulses"}
        self.assertIn("quá nhiều xung rất ngắn", check_remote_press(self.context(), diagnosed)["message"])
        self.device.phase = "learn_retry"
        self.device.event["message"] = "Chưa nhận đúng mẫu: not_ready. Vẫn chờ bước on."
        self.device.sequence += 1
        expected = {"boot_id": "test-boot", "phase": "on", "sequence": 1}
        result = self.controller.chat("Đã bấm nút", "paused", self.context(), expected)
        self.assertEqual(result["result"]["outcome"], "timed_out")
        self.assertIn("Tiếp tục học trên web trước", result["message"])
        self.assertEqual(self.device.calls, [])

    def test_first_press_is_still_received_after_a_second_power_press_or_next_timeout(self):
        expected = {"boot_id": "test-boot", "phase": "on", "sequence": 1}
        for phase, code, message in (
            ("temp_up_1", "LEARN_REJECTED", "Chưa nhận đúng mẫu: wrong_power."),
            ("learn_retry", "LEARN_TIMEOUT", "Hết thời gian chờ."),
        ):
            status = self.device.status()
            status["phase"] = phase
            status["event"] = {"sequence": 3, "step": "temp_up_1", "code": code, "message": message}
            result = check_remote_press(expected, status)
            self.assertTrue(result["received"])
            self.assertIn("Đã thu được lệnh bật", result["message"])
        self.assertEqual(self.device.calls, [])

    def test_preparation_separates_web_ready_from_remote_power(self):
        status = self.device.status()
        status["phase"] = "prepare"
        guidance = guidance_for(status)
        self.assertIn("Trên web bấm Remote đã sẵn sàng", guidance["text"])
        self.assertIn("ON/POWER đúng một lần", guidance["text"])
        self.assertEqual(guidance["remote_setup"]["temperature"], 25)
        self.assertEqual(guidance["remote_setup"]["power"], "TẮT trên remote")

    def test_temperature_retry_returns_to_start_before_repeating_target(self):
        for step, target, before, recovery in (
            ("temp_up_1", 26, 25, "giảm"), ("temp_up_2", 27, 26, "giảm"),
            ("temp_down_1", 26, 27, "tăng"), ("temp_down_2", 25, 26, "tăng"),
        ):
            status = self.device.status()
            status.update(phase=step, event={"step": step, "sequence": 1, "message": f"Mức cần thu {target}°C."})
            guidance = guidance_for(status)
            self.assertEqual(guidance["temperature_step"]["before"], before)
            self.assertEqual(guidance["temperature_step"]["target"], target)
            self.assertIn(f"{recovery} về {before}°C", guidance["temperature_step"]["retry"])
            self.assertIn("che đầu phát", guidance["temperature_step"]["retry"])
        status.update(phase="learn_retry", event={"step": "temp_up_2", "sequence": 2, "message": "Hết thời gian chờ."})
        self.assertIsNone(guidance_for(status)["temperature_step"]["target"])

    def test_reposition_guides_the_inverse_move_while_capture_is_paused(self):
        for step, target, before, action in (("temp_up_1", 27, 26, "tăng"), ("temp_down_1", 27, 28, "giảm")):
            status = self.device.status()
            status.update(phase="learn_reposition", learning_reposition_supported=True,
                          event={"step": step, "sequence": 2, "code": "LEARN_REPOSITION",
                                 "expected_temperature": target})
            guidance = guidance_for(status)
            self.assertFalse(guidance["waiting"])
            self.assertEqual(guidance["remote_setup"]["temperature"], before)
            self.assertIn(f"Đưa remote về {before}°C", guidance["text"])
            self.assertIn(f"bấm {action} đúng một lần", guidance["text"])
            self.assertIn("Bắt đầu thu lại", guidance["text"])
            self.assertEqual(check_remote_press({"boot_id": status["boot_id"], "phase": step, "sequence": 1}, status)["outcome"], "reposition")

    def test_shared_power_button_retry_restores_opposite_remote_state(self):
        for phase, before in (("on", "off"), ("off", "on")):
            status = self.device.status()
            status.update(phase=phase, event={"step": phase, "sequence": 2, "code": "LEARN_REJECTED",
                                            "message": "Chưa nhận đúng mẫu: unknown_state."})
            power = guidance_for(status)["power_step"]
            self.assertEqual(power["before"], before)
            self.assertEqual(power["target"], phase)
            self.assertIn("che đầu phát", power["retry"])
            if phase == "off":
                self.assertIn("BẬT lại", power["retry"])
                self.assertIn("chưa giải mã được trạng thái TẮT", guidance_for(status)["hint"])
                status["capture"] = {"sequence": 3, "step": "off", "semantic": False}
                expected = {"boot_id": "test-boot", "phase": "off", "sequence": 1, "capture_sequence": 2}
                feedback = check_remote_press(expected, status)
                self.assertTrue(feedback["signal_seen"])
                self.assertFalse(feedback["received"])
                self.assertIn("mẫu TẮT", feedback["signal_message"])
        self.assertEqual(self.device.calls, [])

    def test_live_pulses_are_not_accepted_samples_and_old_captures_are_ignored(self):
        expected = {"boot_id": "test-boot", "phase": "temp_up_1", "sequence": 1, "capture_sequence": 5}
        status = self.device.status()
        status.update(phase="temp_up_1", capture={"sequence": 5, "step": "temp_up_1", "semantic": False})
        status["event"] = {"sequence": 2, "step": "temp_up_1", "message": "Mức cần thu 26°C."}
        self.assertFalse(check_remote_press(expected, status)["signal_seen"])
        status["capture"]["sequence"] = 6
        feedback = check_remote_press(expected, status)
        self.assertTrue(feedback["signal_seen"])
        self.assertFalse(feedback["received"])
        self.assertIn("chưa xác nhận đúng mẫu 26°C", feedback["signal_message"])
        status["phase"] = "temp_up_2"
        status["event"]["sequence"] = 3
        self.assertTrue(check_remote_press(expected, status)["received"])
        self.assertEqual(self.device.calls, [])

    def test_each_temperature_and_fan_step_can_be_checked(self):
        for step, (next_step, _) in LEARNING_STEPS.items():
            if next_step is None:
                continue
            with self.subTest(step=step):
                expected = {"boot_id": "test-boot", "phase": step, "sequence": 1}
                status = self.device.status()
                status["phase"], status["event"]["sequence"] = next_step, 2
                self.assertTrue(check_remote_press(expected, status)["received"])

    def test_raw_capture_and_timeout_require_their_own_next_action(self):
        expected = {"boot_id": "test-boot", "phase": "on", "sequence": 1}
        self.device.event = {"step": "on"}
        self.device.sequence = 2
        for phase, outcome in (("learn_raw", "raw_pending"), ("learn_retry", "timed_out")):
            with self.subTest(phase=phase):
                self.device.phase = phase
                result = self.controller.chat("Đã bấm nút", phase, self.context(), expected)
                self.assertTrue(result["ok"])
                self.assertEqual(result["result"]["outcome"], outcome)
                self.assertTrue(result["result"]["continue_ui"])
                self.assertFalse(result["result"]["received"])
                self.assertEqual(self.device.calls, [])

    def test_last_press_distinguishes_saved_and_unsaved_profile(self):
        expected = {"boot_id": "test-boot", "phase": "off", "sequence": 1}
        for phase, code, message in (("idle", "PROFILE_LEARNED_SAVED", "Hồ sơ đã được lưu"),
                                     ("learn_save", "PROFILE_SAVE_FAILED", "còn cần lưu hồ sơ")):
            with self.subTest(phase=phase):
                status = self.device.status()
                status["phase"] = phase
                status["event"] = {"sequence": 2, "code": code}
                result = check_remote_press(expected, status)
                self.assertTrue(result["received"])
                self.assertIn(message, result["message"])

    def test_reboot_or_unrelated_step_cannot_count_as_success(self):
        expected = {"boot_id": "test-boot", "phase": "on", "sequence": 1}
        for phase, boot, sequence, outcome in (
            ("temp_up_1", "new-boot", 2, "session_changed"),
            ("temp_down_1", "test-boot", 3, "step_changed"),
            ("temp_up_1", "test-boot", 1, "step_changed"),
        ):
            with self.subTest(outcome=outcome, sequence=sequence):
                status = self.device.status()
                status.update(phase=phase, boot_id=boot)
                status["event"]["sequence"] = sequence
                result = check_remote_press(expected, status)
                self.assertEqual(result["outcome"], outcome)
                self.assertFalse(result["received"])

    def test_invalid_press_context_is_rejected_without_changing_device(self):
        self.device.phase = "on"
        for sequence in (None, True, -1, 1 << 32, "1"):
            with self.subTest(sequence=sequence):
                expected = {"boot_id": "test-boot", "phase": "on", "sequence": sequence}
                result = self.controller.chat("Đã bấm nút", str(sequence), self.context(), expected)
                self.assertFalse(result["ok"])
                self.assertEqual(self.device.calls, [])

    def test_stale_question_cannot_authorize_a_new_step(self):
        context = copy.deepcopy(self.context())
        self.device.phase = "fan_choice"
        self.device.sequence += 1
        result = self.controller.chat("Có", "one", context)
        self.assertFalse(result["ok"])
        self.assertEqual(self.device.calls, [])
        self.assertIn("thay đổi", result["message"])

    def test_control_during_setup_returns_the_current_prompt(self):
        result = self.controller.chat("Bật điều hòa", "one", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(self.device.calls, [])
        self.assertIn("remote đang điều khiển được", result["message"])

    def test_missing_catalog_explains_recovery_without_claiming_a_match(self):
        self.device.event = {"code": "NO_CATALOG_CANDIDATE"}
        result = self.controller.chat("trạng thái thiết lập", "no-candidate", self.context())
        self.assertTrue(result["ok"])
        self.assertIn("chưa có bộ mã phát phù hợp", result["message"])
        self.assertIn("remote mượn/thay thế", result["message"])
        self.assertEqual(self.device.calls, [])

    def test_help_and_profile_form_are_chat_actions(self):
        guide = self.controller.chat("Hướng dẫn sử dụng", "guide")
        self.assertTrue(guide["ok"])
        self.assertEqual(guide["action"], "show_help")
        self.assertIn("Tạo hồ sơ", guide["message"])
        form = self.controller.chat("Khởi tạo hồ sơ", "form")
        self.assertEqual(form["action"], "show_profiles")
        self.assertEqual(self.device.calls, [])

    def test_cancel_reuses_existing_setup_route(self):
        result = self.controller.chat("Hủy thiết lập", "one", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(self.device.calls, ["cancel_setup"])

    def test_configuration_guide_keeps_current_remote_question(self):
        result = self.controller.chat("Hướng dẫn cấu hình", "configuration-guide", self.context())
        self.assertTrue(result["ok"])
        self.assertEqual(result["action"], "show_config_guide")
        self.assertEqual(result["status"]["phase"], "remote_choice")
        self.assertEqual(self.device.calls, [])

    def test_guidance_uses_the_actual_temperature_in_the_step(self):
        status = self.device.status()
        status["phase"] = "temp_up_2"
        status["event"] = {"message": "Bấm tăng nhiệt độ một lần để màn hình remote hiện 28°C.",
                           "code": "LEARN_PROMPT"}
        guidance = guidance_for(status)
        self.assertIn("lên 28°C", guidance["text"])
        self.assertTrue(guidance["waiting"])
        status["event"]["code"] = "LEARN_REJECTED"
        self.assertIn("chưa khớp", guidance_for(status)["hint"])

    def test_start_control_is_a_profile_selection_prompt(self):
        result = self.controller.chat("Bắt đầu điều khiển", "start")
        self.assertEqual(result["action"], "show_control")
        self.assertEqual(self.device.calls, [])


if __name__ == "__main__":
    unittest.main()
