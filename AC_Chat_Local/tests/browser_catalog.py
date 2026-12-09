"""Check brand/model selection and missing-remote recovery without real IR."""
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from browser_multi import SmartIR
from app import Controller, make_server


class CatalogSmartIR(SmartIR):
    def advance_setup(self, action):
        if action == "remote_no" and getattr(self.server, "reject_no", False):
            self.server.event_code = "NO_CATALOG_CANDIDATE"
            self.server.event_message = "Chưa có bộ mã phát phù hợp."
            return
        super().advance_setup(action)

    def reply(self, body, code=200):
        if (body.get("request_id") and getattr(self.server, "reject_no", False)
                and self.server.commands[-1]["action"] == "remote_no"):
            body.update(ok=False, message="Chưa có bộ mã phát phù hợp với dòng máy đã nhập.")
        super().reply(body, code)


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), CatalogSmartIR)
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
                    esp.phase, esp.sequence, esp.temp, esp.power = "idle", 1, 25, False
                    esp.event_code, esp.event_message, esp.reject_no = "TEST", "Chọn hãng", False
                    page = browser.new_page(viewport={"width": width, "height": height})
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    expect(page.locator('#profile-brand option[value="Daikin"]')).to_be_attached()
                    flow = page.locator("#chat-workflow")

                    def create(brand, name):
                        page.locator("#chat-profile-shortcut").click()
                        form = flow.locator("#chat-profile-form")
                        form.locator('select[name="brand"]').select_option(brand)
                        form.locator('input[name="name"]').fill(name)
                        return form

                    def stop():
                        flow.get_by_role("button", name="Dừng thiết lập", exact=True).click()
                        expect(flow).to_have_count(0)

                    # A model belongs to one brand; punctuation/case do not block search.
                    form = create("Daikin", "Daikin phong ngu")
                    expect(form.locator("[data-model-summary]")).to_contain_text("theo hãng: Daikin")
                    expect(form.locator("[data-model-results]")).not_to_contain_text("RG10B")
                    form.locator(".model-browser > summary").click()
                    form.locator('[name="model_search"]').fill("arc-480 a5")
                    expect(form.locator(".model-result")).to_have_count(1)
                    expect(form.locator(".model-selection-label")).to_have_text("Chọn")
                    form.get_by_role("button", name="ARC480A5", exact=False).click()
                    expect(form.locator(".model-selection-label")).to_have_text("✓ Đã chọn")
                    expect(form.locator("[data-model-summary]")).to_contain_text("ARC480A5")
                    if os.environ.get("SMARTIR_SCREENSHOT_DIR"):
                        target = Path(os.environ["SMARTIR_SCREENSHOT_DIR"])
                        target.mkdir(parents=True, exist_ok=True)
                        page.screenshot(path=str(target / f"model-selected-{width}.png"), full_page=True)
                    form.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                    expect(flow.get_by_role("button", name="Có", exact=True)).to_be_visible()
                    assert esp.commands[-1]["selector"] == "daikin152"
                    stop()

                    # Missing/unlisted models use the entire brand, not a guessed variant.
                    form = create("Daikin", "Daikin chua ro model")
                    form.locator(".model-browser > summary").click()
                    form.locator('[name="model_search"]').fill("ARC999999")
                    expect(form.locator(".model-result")).to_have_count(0)
                    expect(form.locator(".model-empty")).to_contain_text("Chọn theo hãng")
                    form.locator("[data-use-brand]").click()
                    assert page.evaluate("document.documentElement.scrollWidth === innerWidth")
                    assert form.evaluate("el => el.scrollWidth <= el.clientWidth")
                    target = os.environ.get("SMARTIR_SCREENSHOT_DIR")
                    if target:
                        Path(target).mkdir(parents=True, exist_ok=True)
                        page.screenshot(path=str(Path(target) / f"catalog-{width}.png"), full_page=True)
                    form.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                    expect(flow.get_by_role("button", name="Không", exact=True)).to_be_visible()
                    assert esp.commands[-1]["selector"] == "brand:Daikin"
                    flow.get_by_role("button", name="Không", exact=True).click()
                    expect(flow).to_contain_text("Chuẩn bị thử mã")
                    assert esp.commands[-1]["action"] == "remote_no"
                    assert all(command["action"] != "discover_try" for command in esp.commands)
                    stop()

                    # A brand absent from the catalog can still enter remote learning.
                    form = create("__other__", "May hang khac")
                    form.locator('[name="custom_brand"]').fill("Casper")
                    expect(form.locator("[data-profile-route]")).to_contain_text("học trực tiếp")
                    expect(form.locator("[data-model-picker]")).to_be_hidden()
                    form.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                    expect(flow.get_by_role("button", name="Có", exact=True)).to_be_visible()
                    assert esp.commands[-1]["selector"] == "Casper"
                    flow.get_by_role("button", name="Có", exact=True).click()
                    expect(flow).to_contain_text("Chuẩn bị remote")
                    stop()

                    # An encoder-less model is labelled before the user chooses it.
                    form = create("Daikin", "Daikin chi hoc")
                    form.locator(".model-browser > summary").click()
                    form.locator('[name="model_search"]').fill("ARC466A67")
                    expect(form.locator(".model-result")).to_contain_text("Cần remote để học")
                    form.locator(".model-result").click()
                    expect(form.locator("[data-profile-route]")).to_contain_text("chưa có bộ mã phát")

                    # Switching brands clears an earlier model and stale search text.
                    form.locator('select[name="brand"]').select_option("LG")
                    expect(form.locator('[name="model_search"]')).to_have_value("")
                    form.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                    expect(flow.get_by_role("button", name="Có", exact=True)).to_be_visible()
                    assert esp.commands[-1]["selector"] == "brand:LG"
                    stop()

                    # Unknown brand + no remote explains the missing capability and stops.
                    form = create("__unknown__", "Chua biet hang")
                    form.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                    expect(flow.get_by_role("button", name="Không", exact=True)).to_be_visible()
                    assert esp.commands[-1]["selector"] == "auto"
                    esp.reject_no = True
                    flow.get_by_role("button", name="Không", exact=True).click()
                    expect(flow).to_contain_text("Danh mục hiện chưa có bộ mã phát phù hợp")
                    before = list(esp.commands)
                    flow.get_by_role("button", name="Thiếu model hoặc mất remote?", exact=True).click()
                    expect(page.locator("#chat-config-guide")).to_contain_text("remote mượn/thay thế")
                    assert esp.commands == before
                    assert all(command["action"] in {"setup_start", "cancel_setup", "remote_yes", "remote_no"}
                               for command in esp.commands)
                    assert not errors, errors
                    page.close()
                browser.close()
                print("PASS desktop/phone: exact model, whole brand, missing model, other/unknown brand, no remote, unsupported recovery; no IR")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
