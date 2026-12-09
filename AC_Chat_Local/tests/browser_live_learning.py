"""Read-only live capture feedback and recovery to an absolute temperature."""
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from browser_remote_press import CaptureSmartIR
from app import Controller, make_server


class LiveSmartIR(CaptureSmartIR):
    def advance_setup(self, action):
        super().advance_setup(action)
        if self.server.phase == "temp_up_2":
            self.server.event_message = "Bấm tăng một lần tới 27°C."


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), LiveSmartIR)
        controller = Controller(Path(tmp) / "config.json")
        controller.config.update(mode="hardware", device_url=f"http://127.0.0.1:{esp.server_port}",
                                 api_key="test-key-12345678")
        server = make_server(0, controller)
        for http in (esp, server):
            threading.Thread(target=http.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel="chrome", headless=True)
                for width, height in ((1440, 1000), (390, 844)):
                    esp.commands, esp.profiles, esp.selected_slot = [], [], -1
                    esp.phase, esp.sequence, esp.temp, esp.power = "temp_up_1", 100, 25, True
                    esp.event_step, esp.event_code = "temp_up_1", "LEARN_PROMPT"
                    esp.event_message = "Bấm tăng nhiệt độ tới 26°C."
                    esp.capture = {"sequence": 10, "step": "on", "reason": "none", "semantic": True}
                    page = browser.new_page(viewport={"width": width, "height": height})
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    page.locator("#chat-resume-learning").click()
                    flow = page.locator("#chat-workflow")
                    feedback = flow.locator(".step-feedback")
                    expect(flow.locator(".remote-setup")).to_contain_text("25°C → 26°C")

                    # A fresh undecodable signal does not become a successfully learned 26C sample.
                    esp.capture = {"sequence": 11, "step": "temp_up_1", "reason": "unknown_state", "semantic": False}
                    esp.event_code, esp.event_message, esp.sequence = "LEARN_REJECTED", "Chưa nhận đúng mẫu: unknown_state. Cần 26°C.", 101
                    expect(feedback).to_have_attribute("data-capture-state", "signal", timeout=5000)
                    expect(feedback).to_contain_text("chưa xác nhận đúng mẫu 26°C")
                    flow.get_by_role("button", name="Remote đã ở mức cần thu?", exact=True).click()
                    guide = page.locator("#chat-config-guide")
                    expect(guide).to_contain_text("giảm về 25°C")
                    expect(guide).to_contain_text("tới 26°C")
                    expect(guide).to_contain_text("Không bấm tăng tiếp từ 26°C")
                    assert esp.commands == []
                    guide.get_by_role("button", name="Về bước đang làm", exact=True).click()

                    # Even if later noise overwrites the last capture, advancing one step proves acceptance.
                    esp.phase, esp.event_step = "temp_up_2", "temp_up_2"
                    esp.event_code, esp.event_message, esp.sequence = "LEARN_REJECTED", "Chưa nhận đúng mẫu: unknown_state. Cần 27°C.", 103
                    esp.capture = {"sequence": 13, "step": "temp_up_2", "reason": "unknown_state", "semantic": False}
                    expect(feedback).to_have_attribute("data-capture-state", "received", timeout=5000)
                    expect(feedback).to_contain_text("Đã thu đúng mẫu 26°C")
                    expect(flow.get_by_role("heading", name="Tăng nhiệt độ lần 1", exact=True)).to_be_visible()
                    target = os.environ.get("SMARTIR_SCREENSHOT_DIR")
                    if target:
                        Path(target).mkdir(parents=True, exist_ok=True)
                        page.screenshot(path=str(Path(target) / f"live-received-{width}.png"), full_page=True)
                    flow.get_by_role("button", name="Đã bấm nút", exact=True).click()
                    expect(flow.get_by_role("heading", name="Tăng nhiệt độ lần 2", exact=True)).to_be_visible()
                    expect(flow.locator(".remote-setup")).to_contain_text("26°C → 27°C")
                    assert esp.commands == []

                    # A timeout never invents a target; resuming reads the exact step again.
                    esp.phase, esp.event_code, esp.sequence = "learn_retry", "LEARN_TIMEOUT", 104
                    esp.event_message = "Hết thời gian chờ."
                    expect(flow.get_by_role("button", name="Tiếp tục học", exact=True)).to_be_visible(timeout=5000)
                    expect(flow.locator(".remote-setup")).to_contain_text("26°C → 27°C")
                    with page.expect_response(lambda r: r.url.endswith("/api/setup") and r.request.method == "POST") as resumed:
                        flow.get_by_role("button", name="Tiếp tục học", exact=True).click()
                    assert resumed.value.json()["result"]["ok"]
                    expect(page.locator("#send")).to_be_enabled()
                    expect(flow.locator(".remote-setup")).to_contain_text("26°C → 27°C")
                    expect(feedback).to_have_attribute("data-capture-state", "waiting")
                    assert [command["action"] for command in esp.commands] == ["learn_retry"], esp.commands

                    # A shared POWER key needs ON -> OFF, and an unknown frame must not save the profile.
                    esp.phase, esp.event_step, esp.event_code, esp.sequence = "off", "off", "LEARN_PROMPT", 200
                    esp.event_message = "Bấm POWER để tắt."
                    page.reload()
                    page.locator("#chat-resume-learning").click()
                    expect(flow.locator(".remote-setup")).to_contain_text("Remote đang BẬT")
                    flow.get_by_role("button", name="Remote đã tắt nhưng chưa thu?", exact=True).click()
                    expect(guide).to_contain_text("BẬT lại")
                    expect(guide).to_contain_text("một lần để TẮT")
                    guide.get_by_role("button", name="Về bước đang làm", exact=True).click()
                    esp.capture = {"sequence": 14, "step": "off", "reason": "unknown_state", "semantic": False}
                    esp.event_code, esp.event_message, esp.sequence = "LEARN_REJECTED", "Chưa nhận đúng mẫu: unknown_state.", 201
                    expect(feedback).to_have_attribute("data-capture-state", "signal", timeout=5000)
                    expect(feedback).to_contain_text("chưa xác nhận đúng mẫu TẮT")
                    esp.phase, esp.event_code, esp.sequence = "idle", "PROFILE_LEARNED_SAVED", 202
                    esp.capture = {"sequence": 15, "step": "off", "reason": "none", "semantic": True}
                    esp.profiles, esp.selected_slot, esp.power = [{"slot": 0, "name": "12"}], 0, False
                    expect(feedback).to_have_attribute("data-capture-state", "received", timeout=5000)
                    expect(feedback).to_contain_text("Hồ sơ đã được lưu")
                    flow.get_by_role("button", name="Đã bấm nút", exact=True).click()
                    expect(flow).to_have_count(0)
                    assert [command["action"] for command in esp.commands] == ["learn_retry"]
                    assert page.evaluate("document.documentElement.scrollWidth === innerWidth")
                    assert not errors, errors
                    page.close()
                browser.close()
                print("PASS live pulse/accepted distinction, exact target recovery, acknowledgement, stale capture after resume, desktop/phone; no IR")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
