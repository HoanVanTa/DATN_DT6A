"""Exercise all learning results against a changing ESP32 status."""
from http.server import ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading
from urllib.parse import parse_qs

from playwright.sync_api import expect, sync_playwright

from app import Controller, make_server
from browser_multi import SmartIR
from conversation import LEARNING_STEPS


class ChangingCaptureESP(SmartIR):
    def reply(self, body, code=200):
        if "event" in body:
            body["learning_reposition_supported"] = True
            body["learning_reposition_all_steps"] = self.server.pause_all_steps
            temperature = {"temp_up_1": 27, "temp_up_2": 28, "temp_down_1": 27}.get(self.server.event_step, 26)
            body["event"].update(slot=0, expected_temperature=temperature)
        return super().reply(body, code)

    def do_POST(self):
        assert self.headers["X-AC-Key"] == "test-key-12345678"
        fields = {key: values[0] for key, values in parse_qs(
            self.rfile.read(int(self.headers["Content-Length"])).decode()).items()}
        action = fields["action"]
        self.server.attempts.append((action, int(fields["sequence"])))
        if self.server.changes:
            change = self.server.changes.pop(0)
            self.server.sequence += 1
            if change == "advance":
                self.server.phase = self.server.event_step = "temp_up_2"
                self.server.event_code = "LEARN_PROMPT"
            elif change == "timeout":
                self.server.phase = "learn_retry"
                self.server.event_code = "LEARN_TIMEOUT"
        ok = int(fields["sequence"]) == self.server.sequence
        if ok:
            self.server.commands.append(action)
            if action == "learn_reposition":
                assert self.server.event_step in LEARNING_STEPS
                self.server.phase, self.server.event_code = "learn_reposition", "LEARN_REPOSITION"
            elif action == "learn_ready":
                assert self.server.phase == "prepare"
                self.server.phase = self.server.event_step = "on"
                self.server.event_code = "LEARN_PROMPT"
            elif action == "learn_accept":
                assert self.server.phase == "learn_raw"
                self.server.phase = self.server.event_step = LEARNING_STEPS[self.server.event_step][0]
                self.server.event_code = "LEARN_PROMPT"
            else:
                assert action == "learn_retry" and self.server.phase in {"learn_reposition", "learn_retry"}
                self.server.phase, self.server.event_code = self.server.event_step, "LEARN_PROMPT"
            self.server.sequence += 1
        message = "Đã chuyển trạng thái." if ok else "Bước thiết lập đã thay đổi. Đọc hướng dẫn mới rồi thử lại."
        self.reply({"ok": ok, "message": message, "ir_sent": False,
                    "boot_id": "test-boot", "request_id": fields["request_id"]})


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), ChangingCaptureESP)
        esp.start_temperature, esp.temp, esp.power = 26, 26, True
        esp.selected_slot, esp.profiles = -1, []
        controller = Controller(Path(tmp) / "config.json")
        controller.config.update(mode="hardware", device_url=f"http://127.0.0.1:{esp.server_port}", api_key="test-key-12345678")
        server = make_server(0, controller)
        for service in (esp, server):
            threading.Thread(target=service.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as playwright:
                browser = playwright.chromium.launch(channel="chrome", headless=True)
                for width in (1440, 375):
                    page = browser.new_page(viewport={"width": width, "height": 820})
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    actions = page.locator("#profile-actions")
                    heading = page.locator("#profile-heading")
                    instruction = page.locator("#profile-instruction")
                    retry = actions.get_by_role("button", name="Thu lại", exact=True)
                    resume = actions.get_by_role("button", name="Bắt đầu thu lại", exact=True)
                    pressed = actions.get_by_role("button", name="Đã bấm nút", exact=True)
                    continue_wait = actions.get_by_role("button", name="Tiếp tục chờ", exact=True)
                    next_step = actions.get_by_role("button", name="Sang bước tiếp theo", exact=True)
                    raw = actions.get_by_role("button", name="Xác nhận mẫu RAW", exact=True)
                    notices = page.locator("#climate-notifications")

                    def open_step(step, *changes, phase=None, code="LEARN_REJECTED", pause_all=True):
                        esp.commands, esp.attempts, esp.changes = [], [], list(changes)
                        esp.pause_all_steps = pause_all
                        esp.phase, esp.event_step = phase or step, step
                        esp.sequence, esp.event_code = 100, code
                        esp.event_message = "Chưa nhận đúng mẫu: bad_envelope."
                        page.goto(f"http://127.0.0.1:{server.server_port}")
                        page.locator("#learn-panel").evaluate("panel => { panel.open = true; }")
                        page.evaluate("""window.addEventListener('room-ac-status', ({detail}) => {
                            window.lastCaptureEvent = detail.event?.sequence;
                        });""")

                    def confirm_failure():
                        pressed.click()
                        expect(heading).to_have_text("Cần thu lại")
                        expect(retry).to_be_enabled()

                    def report_event(code, phase):
                        esp.phase, esp.event_code = phase, code
                        esp.sequence += 1
                        page.wait_for_function("sequence => window.lastCaptureEvent === sequence", arg=esp.sequence)

                    open_step("prepare", code="LEARN_PROMPT")
                    expect(heading).to_have_text("Chuẩn bị remote")
                    expect(instruction).to_have_text("Chọn COOL, 26°C và quạt AUTO nếu có. Sau đó tắt remote bằng OFF/POWER.")
                    actions.get_by_role("button", name="Remote đã sẵn sàng").click()
                    expect(heading).to_have_text("Thu lệnh BẬT")

                    for step in LEARNING_STEPS:
                        open_step(step)
                        expect(actions.get_by_role("button")).to_have_text(["Đã bấm nút", "Dừng thiết lập"])
                        report_event("LEARN_REJECTED", step)
                        expect(pressed).to_be_enabled()
                        expect(retry).to_have_count(0)
                        confirm_failure()

                    open_step("on", pause_all=False)
                    confirm_failure()
                    retry.click()
                    expect(instruction).to_contain_text("tắt bằng OFF/POWER")
                    expect(instruction).to_contain_text("Che đầu phát")
                    resume.click()
                    expect(pressed).to_be_enabled()
                    for _ in range(2):
                        report_event("LEARN_REJECTED", "on")
                        expect(pressed).to_be_enabled()
                        expect(retry).to_have_count(0)
                        expect(heading).to_have_text("Thu lệnh BẬT")
                    confirm_failure()
                    assert not esp.commands

                    retry.click()
                    resume.click()
                    expect(pressed).to_be_enabled()
                    report_event("LEARN_TIMEOUT", "learn_retry")
                    expect(heading).to_have_text("Thu lệnh BẬT")
                    expect(instruction).to_contain_text("Lượt chờ đã hết")
                    expect(pressed).to_be_enabled()
                    expect(retry).to_have_count(0)
                    continue_wait.click()
                    expect(pressed).to_be_enabled()
                    expect(instruction).to_contain_text("bấm COOL hoặc ON/POWER một lần")
                    assert esp.commands == ["learn_retry"]
                    report_event("LEARN_TIMEOUT", "learn_retry")
                    confirm_failure()
                    expect(instruction).to_contain_text("Đã hết thời gian chờ thu")
                    expect(retry).to_be_enabled()

                    page.reload()
                    page.locator("#learn-panel").evaluate("panel => { panel.open = true; }")
                    expect(continue_wait).to_be_enabled()
                    expect(retry).to_have_count(0)

                    open_step("on", code="LEARN_PROMPT")
                    checks = []

                    def capture_between_reads(route):
                        response = route.fetch()
                        checks.append(response.json()["result"]["outcome"])
                        if len(checks) == 1:
                            esp.phase = esp.event_step = "temp_up_1"
                            esp.sequence += 1
                        route.fulfill(response=response)

                    page.route("**/api/setup/check-press", capture_between_reads)
                    pressed.click()
                    expect(heading).to_have_text("Đã thu đúng mẫu")
                    expect(retry).to_have_count(0)
                    assert checks == ["waiting", "received"]
                    page.unroute("**/api/setup/check-press")

                    open_step("on")
                    report_event("RAW_CONFIRM_REQUIRED", "learn_raw")
                    expect(raw).to_have_count(0)
                    pressed.click()
                    expect(raw).to_be_enabled()
                    expect(retry).to_be_visible()
                    raw.click()
                    expect(instruction).to_contain_text("Từ 26°C, bấm tăng một lần lên 27°C")
                    assert esp.commands == ["learn_accept"]

                    open_step("on")
                    report_event("RAW_CONFIRM_REQUIRED", "learn_raw")
                    pressed.click()
                    retry.click()
                    expect(instruction).to_contain_text("tắt bằng OFF/POWER")
                    expect(instruction).not_to_contain_text("Che đầu phát")
                    resume.click()
                    expect(pressed).to_be_enabled()
                    assert esp.commands == ["learn_reposition", "learn_retry"]

                    open_step("temp_up_1", "noise")
                    confirm_failure()
                    retry.click()
                    expect(instruction).to_contain_text("Đưa remote về 26°C")
                    expect(instruction).not_to_contain_text("Che đầu phát")
                    expect(resume).to_be_focused()
                    assert esp.attempts == [("learn_reposition", 100), ("learn_reposition", 101)]
                    assert esp.commands == ["learn_reposition"]
                    esp.changes = ["noise", "noise"]
                    resume.click()
                    expect(instruction).to_contain_text("ESP32 chưa mở lượt thu")
                    assert esp.commands == ["learn_reposition"]
                    resume.click()
                    expect(instruction).to_contain_text("Từ 26°C, bấm tăng một lần lên 27°C")
                    assert esp.commands == ["learn_reposition", "learn_retry"]
                    report_event("LEARN_REJECTED", "temp_up_1")
                    expect(pressed).to_be_enabled()
                    esp.event_step = "temp_up_2"
                    report_event("RAW_CONFIRM_REQUIRED", "learn_raw")
                    expect(heading).to_have_text("Đã thu đúng mẫu")
                    expect(instruction).to_be_hidden()
                    expect(actions.get_by_role("button")).to_have_text(["Sang bước tiếp theo"])
                    report_event("LEARN_REJECTED", "temp_up_2")
                    expect(heading).to_have_text("Đã thu đúng mẫu")
                    next_step.click()
                    expect(instruction).to_contain_text("Từ 27°C, bấm tăng một lần lên 28°C")
                    expect(retry).to_have_count(0)
                    expect(notices).to_be_empty()

                    open_step("temp_up_1", "advance")
                    confirm_failure()
                    retry.click()
                    expect(heading).to_have_text("Đã thu đúng mẫu")
                    next_step.click()
                    expect(instruction).to_contain_text("Từ 27°C, bấm tăng một lần lên 28°C")
                    expect(resume).to_have_count(0)
                    assert esp.attempts == [("learn_reposition", 100)] and not esp.commands
                    expect(notices).to_be_empty()

                    open_step("temp_up_1", "timeout")
                    confirm_failure()
                    retry.click()
                    expect(instruction).to_contain_text("Đưa remote về 26°C")
                    expect(instruction).not_to_contain_text("Che đầu phát")
                    assert esp.attempts == [("learn_reposition", 100)] and not esp.commands
                    resume.click()
                    expect(instruction).to_contain_text("Từ 26°C, bấm tăng một lần lên 27°C")
                    assert esp.commands == ["learn_retry"]

                    open_step("temp_up_1", "noise", "noise")
                    confirm_failure()
                    retry.click()
                    expect(instruction).to_contain_text("Che đầu phát")
                    expect(instruction).to_contain_text("Đưa remote về 26°C")
                    assert len(esp.attempts) == 2 and not esp.commands
                    resume.click()
                    expect(instruction).to_contain_text("Từ 26°C, bấm tăng một lần lên 27°C")
                    expect(notices).to_be_empty()
                    assert not errors, errors
                    page.close()
                    print(f"PASS {width}px: manual confirmation in every step, retry, timeout, and concurrent events", flush=True)
                browser.close()
        finally:
            for service in (server, esp):
                service.shutdown()
                service.server_close()


if __name__ == "__main__":
    run()
