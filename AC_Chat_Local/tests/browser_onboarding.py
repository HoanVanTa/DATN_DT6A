"""Regression checks for the first screen and replacing an unfinished learning session."""
from http.server import ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from browser_multi import SmartIR
from app import Controller, make_server


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), SmartIR)
        esp.commands, esp.phase, esp.sequence = [], "idle", 1
        esp.profiles = [{"slot": 0, "name": "Funiki phòng khách"}]
        esp.selected_slot, esp.temp, esp.power = 0, 25, False
        threading.Thread(target=esp.serve_forever, daemon=True).start()
        controller = Controller(Path(tmp) / "config.json")
        controller.configure({"mode": "hardware", "device_url": f"http://127.0.0.1:{esp.server_port}",
                              "api_key": "test-key-12345678"})
        server = make_server(0, controller)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel="chrome", headless=True)
                page = browser.new_page(viewport={"width": 390, "height": 844})
                errors = []
                page.on("pageerror", lambda error: errors.append(str(error)))
                page.goto(f"http://127.0.0.1:{server.server_port}")
                flow = page.locator("#chat-workflow")
                expect(page.locator("#welcome-profile-summary")).to_contain_text("Đã có 1 hồ sơ")
                assert esp.commands == []
                page.locator("#chat-start-control").click()
                expect(flow).to_contain_text("Sẵn sàng điều khiển")
                assert esp.commands == []  # Starting the UI does not turn the AC on.

                # A first-time user sees a clear create action instead of an automatic wizard.
                esp.profiles, esp.selected_slot = [], -1
                page.reload()
                expect(page.locator("#welcome-profile-summary")).to_contain_text("chưa có hồ sơ")
                expect(page.locator("#chat-start-control")).to_be_hidden()
                expect(flow).to_have_count(0)
                expect(page.locator("#chat-create-profile")).to_be_visible()
                page.locator("#chat-create-profile").click()
                expect(flow.locator("#chat-profile-form")).to_be_visible()
                flow.locator('select[name="brand"]').select_option("Funiki")
                flow.locator('input[name="name"]').fill("Phòng ngủ")
                flow.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                flow.get_by_role("button", name="Có", exact=True).click()
                expect(flow).to_contain_text("mình sẽ học tín hiệu")
                flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True).click()
                expect(flow).to_contain_text("Mình đang chờ tín hiệu")
                expect(flow.locator(".step-feedback")).to_contain_text("Bấm remote xong, chọn Đã bấm nút")

                # Model the ESP accepting a frame. The next prompt includes what was captured.
                esp.phase, esp.event_code = "temp_up_1", "LEARN_PROMPT"
                esp.event_message = "Bấm tăng nhiệt độ một lần để màn hình remote hiện 26°C."
                esp.sequence += 1
                page.wait_for_timeout(1000)
                expect(flow.get_by_role("heading", name="Học lệnh bật", exact=True)).to_be_visible()
                before = list(esp.commands)
                flow.get_by_role("button", name="Đã bấm nút", exact=True).click()
                expect(flow).to_contain_text("đã nhận được lệnh bật")
                expect(flow).to_contain_text("lên 26°C")
                assert esp.commands == before
                before = list(esp.commands)
                page.locator("#chat-profile-shortcut").click()
                expect(flow).to_contain_text("Bạn đang có một phiên học dở")
                assert esp.commands == before
                flow.get_by_role("button", name="Tiếp tục học", exact=True).click()
                expect(flow).to_contain_text("lên 26°C")
                page.locator("#chat-profile-shortcut").click()
                expect(flow.get_by_role("button", name="Tạo hồ sơ khác", exact=True)).to_be_enabled()
                esp.sequence += 1
                page.wait_for_timeout(1000)
                flow.get_by_role("button", name="Tạo hồ sơ khác", exact=True).click()
                expect(flow.locator("#chat-profile-form")).to_be_visible()
                assert esp.commands[-1]["action"] == "cancel_setup"

                # Reloading an unfinished session returns to the welcome choices.
                esp.profiles, esp.selected_slot, esp.phase = [{"slot": 0, "name": "Funiki phòng khách"}], 0, "on"
                esp.sequence += 1
                page.reload()
                expect(page.locator("#chat-start-control")).to_be_visible()
                expect(page.locator("#chat-resume-learning")).to_be_visible()
                page.locator("#chat-start-control").click()
                flow.get_by_role("button", name="Dùng hồ sơ đã lưu", exact=True).click()
                expect(flow.get_by_role("button", name="Bắt đầu điều khiển", exact=True)).to_be_enabled()
                flow.get_by_role("button", name="Bắt đầu điều khiển", exact=True).click()
                expect(flow).to_contain_text("Sẵn sàng điều khiển")
                assert not errors, errors
                assert page.evaluate("document.documentElement.scrollWidth === window.innerWidth")
                browser.close()
                print("PASS welcome with/without profiles, start control without IR, create during learning, resume, contextual capture prompts")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
