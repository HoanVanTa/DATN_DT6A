"""Check remote acknowledgements against fake ESP captures, without real IR."""
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from browser_multi import SmartIR
from app import Controller, make_server


class CaptureSmartIR(SmartIR):
    def advance_setup(self, action):
        if action in {"learn_reject", "learn_retry"}:
            assert self.server.phase == {"learn_reject": "learn_raw", "learn_retry": "learn_retry"}[action]
            self.server.phase = self.server.event_step
        elif action == "learn_fans":
            assert self.server.phase == "fan_choice"
            self.server.phase = "fan_low"
        else:
            return super().advance_setup(action)
        self.server.event_step = self.server.phase
        self.server.event_code = "LEARN_PROMPT"
        self.server.event_message = "Bấm nút đúng hướng dẫn, giữ COOL và 26°C."


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), CaptureSmartIR)
        controller = Controller(Path(tmp) / "config.json")
        controller.config.update(mode="hardware", device_url=f"http://127.0.0.1:{esp.server_port}",
                                 api_key="test-key-12345678")
        server = make_server(0, controller)
        for http in (esp, server):
            threading.Thread(target=http.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel="chrome", headless=True)
                for size in ({"width": 1440, "height": 1000}, {"width": 390, "height": 844}):
                    esp.commands, esp.profiles, esp.selected_slot = [], [], -1
                    esp.phase, esp.sequence, esp.temp, esp.power = "on", 1, 25, False
                    esp.event_code, esp.event_message, esp.event_step = "LEARN_PROMPT", "Bấm ON một lần.", "on"
                    page = browser.new_page(viewport=size)
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    flow = page.locator("#chat-workflow")
                    page.locator("#chat-resume-learning").click()
                    pressed = lambda: flow.get_by_role("button", name="Đã bấm nút", exact=True)

                    # Saying the button was pressed cannot create a capture.
                    pressed().click()
                    expect(flow.locator(".step-feedback")).to_contain_text("chưa nhận được tín hiệu phù hợp")
                    expect(flow.get_by_role("heading", name="Học lệnh bật", exact=True)).to_be_visible()
                    assert esp.commands == []
                    esp.event_code, esp.sequence = "LEARN_REJECTED", 2
                    pressed().click()
                    expect(flow.locator(".step-feedback")).to_contain_text("Có tín hiệu đến mắt thu, nhưng chưa khớp")
                    assert esp.commands == []

                    esp.event_message, esp.sequence = "Chưa nhận đúng mẫu: bad_envelope. Vẫn chờ bước on.", 3
                    expect(flow.locator(".step-feedback")).to_contain_text("chuỗi xung", timeout=5000)

                    # Polling observes success but leaves the old question for the user's acknowledgement.
                    esp.phase, esp.event_code, esp.event_step = "temp_up_1", "LEARN_PROMPT", "temp_up_1"
                    esp.event_message, esp.sequence = "Tăng nhiệt độ lên 26°C.", 4
                    page.wait_for_timeout(1100)
                    expect(flow.get_by_role("heading", name="Học lệnh bật", exact=True)).to_be_visible()
                    expect(page.locator("#profile-actions").get_by_role("button", name="Đã bấm nút", exact=True)).to_be_visible()
                    pressed().click()
                    expect(page.locator("#messages")).to_contain_text("Đã thu được lệnh bật rồi nhé.")
                    expect(flow).to_contain_text("Tăng nhiệt độ lần 1")
                    expect(flow).to_contain_text("lên 26°C")
                    assert esp.commands == []
                    screenshot_dir = os.environ.get("SMARTIR_SCREENSHOT_DIR")
                    if screenshot_dir:
                        target = Path(screenshot_dir)
                        target.mkdir(parents=True, exist_ok=True)
                        page.screenshot(path=str(target / f"remote-press-{size['width']}.png"), full_page=True)

                    # Undecoded samples need a separate, explicit accept/reject choice.
                    esp.phase, esp.event_step, esp.event_code = "learn_raw", "temp_up_1", "RAW_CONFIRM_REQUIRED"
                    esp.sequence += 1
                    pressed().click()
                    expect(flow.get_by_role("button", name="Xác nhận mẫu RAW", exact=True)).to_be_visible()
                    expect(page.locator("#messages")).to_contain_text("chưa giải mã được trạng thái")
                    assert esp.commands == []
                    flow.get_by_role("button", name="Thu lại", exact=True).click()
                    expect(pressed()).to_be_enabled()

                    # Expiring the receiver does not count as receiving a frame.
                    esp.phase, esp.event_step, esp.event_code = "learn_retry", "temp_up_1", "LEARN_TIMEOUT"
                    esp.sequence += 1
                    expect(flow.get_by_role("button", name="Tiếp tục học", exact=True)).to_be_visible()
                    expect(flow).to_contain_text("Đã hết lượt chờ 90 giây")
                    flow.get_by_role("button", name="Tiếp tục học", exact=True).click()
                    expect(pressed()).to_be_enabled()

                    def capture(next_phase, message="Bấm theo hướng dẫn, giữ COOL và 26°C."):
                        esp.phase, esp.event_step, esp.event_code = next_phase, next_phase, "LEARN_PROMPT"
                        esp.event_message = message
                        esp.sequence += 1

                    capture("temp_up_2", "Tăng nhiệt độ lên 27°C.")
                    page.locator("#chat-input").fill("Tôi đã bấm")
                    page.locator("#send").click()
                    expect(flow).to_contain_text("Tăng nhiệt độ lần 2")
                    for next_phase, title in (("temp_down_1", "Giảm nhiệt độ lần 1"),
                                              ("temp_down_2", "Giảm nhiệt độ lần 2"),
                                              ("fan_choice", "Học tốc độ quạt")):
                        capture(next_phase)
                        pressed().click()
                        expect(flow).to_contain_text(title)
                    flow.get_by_role("button", name="Có, học thêm quạt", exact=True).click()
                    expect(flow).to_contain_text("Quạt thấp")
                    for next_phase, title in (("fan_medium", "Quạt vừa"), ("fan_high", "Quạt cao"),
                                              ("fan_auto", "Quạt tự động"), ("off", "Học lệnh tắt")):
                        capture(next_phase)
                        pressed().click()
                        expect(flow).to_contain_text(title)

                    # The final OFF question also stays until acknowledged, despite a saved profile.
                    esp.profiles, esp.selected_slot = [{"slot": 0, "name": "Funiki phòng khách"}], 0
                    capture("idle")
                    esp.event_code = "PROFILE_LEARNED_SAVED"
                    page.wait_for_timeout(1100)
                    expect(flow).to_contain_text("Học lệnh tắt")
                    power_controls = page.locator('[data-command="Bật điều hòa"]')
                    assert power_controls.count() > 0
                    for button in power_controls.all():
                        expect(button).to_be_disabled()
                    pressed().click()
                    expect(page.locator("#messages")).to_contain_text("Đã thu được lệnh tắt rồi nhé. Hồ sơ đã được lưu.")
                    expect(flow).to_have_count(0)
                    expect(page.locator("#chat-start-control")).to_be_visible()
                    assert [command["action"] for command in esp.commands] == ["learn_reject", "learn_retry", "learn_fans"]
                    assert not errors, errors
                    assert page.evaluate("document.documentElement.scrollWidth === window.innerWidth")
                    assert page.locator("#messages").evaluate("el => el.scrollWidth <= el.clientWidth")
                    page.close()
                browser.close()
                print("PASS desktop and phone: remote press checks, no signal, rejected, RAW, timeout, all temperature/fan steps, final save; no IR")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
