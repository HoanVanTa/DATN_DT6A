"""Browser integration against a simulated ESP32 HTTP endpoint."""
import sys
import tempfile
import threading
from http.server import ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs
from playwright.sync_api import expect, sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_chat import FakeESP
from app import Controller, make_server
from web_auth import WebAuth


class SmartIR(FakeESP):
    def reply(self, body, code=200):
        try:
            super().reply(body, code)
        except (BrokenPipeError, ConnectionAbortedError, ConnectionResetError):
            pass

    def do_GET(self):
        assert self.headers["X-AC-Key"] == "test-key-12345678"
        if self.path == "/api/profiles":
            return self.reply({"profiles": getattr(self.server, "profiles", [{"slot": 0, "name": "Funiki phòng khách"}])})
        slot = getattr(self.server, "selected_slot", 0)
        return self.reply({
            "firmware": "smartir-multi-ac-chat-1", "boot_id": "test-boot",
            "storage_ready": True, "configuring": self.server.phase != "idle",
            "phase": self.server.phase,
            "learning_start_temperature": getattr(self.server, "start_temperature", 25),
            "learning_fan": getattr(self.server, "learning_fan", 0),
            "learning_expected_fan": getattr(self.server, "learning_expected_fan", 0),
            "capabilities": getattr(self.server, "capabilities", None),
            "capture": getattr(self.server, "capture", {}),
            "event": {"sequence": self.server.sequence, "message": getattr(self.server, "event_message", "Hướng dẫn thử"),
                      "code": getattr(self.server, "event_code", "TEST"),
                      "step": getattr(self.server, "event_step", self.server.phase)},
            "state": {"slot": slot, "profile": "Funiki phòng khách" if slot >= 0 else "", "temperature": self.server.temp,
                      "power": self.server.power, "fan": getattr(self.server, "fan", 0)},
        })

    def do_POST(self):
        assert self.headers["X-AC-Key"] == "test-key-12345678"
        assert self.headers["Content-Type"] == "application/x-www-form-urlencoded"
        fields = {key: values[0] for key, values in parse_qs(
            self.rfile.read(int(self.headers["Content-Length"])).decode()).items()}
        assert fields["boot_id"] == "test-boot"
        self.server.commands.append(fields)
        action = fields["action"]
        if action == "setup_start":
            self.server.start_temperature = int(fields.get("start_temperature", 26))
        climate = action in ("power", "temperature", "adjust_temperature", "fan")
        sent = climate or action == "discover_try"
        if climate:
            assert fields["slot"] == "0"
            if action == "power":
                self.server.power = fields["value"] == "true"
            elif action == "temperature":
                self.server.temp = int(fields["value"])
                self.server.power = True
            elif action == "adjust_temperature":
                self.server.temp += int(fields["value"])
                self.server.power = True
            else:
                assert fields["value"] in ("0", "1", "2", "3")
                self.server.power = True
        else:
            assert int(fields["sequence"]) == self.server.sequence
            if action == "cancel_setup":
                self.server.phase = "idle"
            elif action == "select":
                assert self.server.phase == "idle"
                self.server.selected_slot = int(fields["slot"])
            elif action in ("sync_on", "sync_off"):
                assert self.server.phase == "idle"
                self.server.power = action == "sync_on"
            else:
                self.advance_setup(action)
        self.server.sequence += 1
        self.reply({"ok": True, "boot_id": fields["boot_id"], "request_id": fields["request_id"],
                    "status": "sent" if sent else "updated", "ir_sent": sent, "message": "ESP32 thử nghiệm"})

    def advance_setup(self, action):
        steps = {"setup_start": ("idle", "remote_choice"), "remote_no": ("remote_choice", "discover_ready"),
                 "discover_ready": ("discover_ready", "discover_try"),
                 "discover_try": ("discover_try", "discover_feedback"),
                 "discover_yes": ("discover_feedback", "idle"),
                 "remote_yes": ("remote_choice", "prepare"),
                 "learn_ready": ("prepare", "on"), "cancel_setup": ("on", "idle")}
        before, after = steps[action]
        assert self.server.phase == before
        self.server.phase = after


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), SmartIR)
        esp.commands, esp.phase, esp.sequence = [], "idle", 1
        esp.temp, esp.power = 25, False
        threading.Thread(target=esp.serve_forever, daemon=True).start()
        controller = Controller(Path(tmp) / "config.json")
        controller.configure({"mode": "hardware", "device_url": f"http://127.0.0.1:{esp.server_port}",
                              "api_key": "test-key-12345678"})
        auth = WebAuth(Path(tmp) / "security.sqlite3")
        credentials = {"username": "smartir", "password": "browser-test-1234"}
        auth.create(credentials)
        server = make_server(0, controller, auth=auth)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel="chrome", headless=True)
                url = f"http://127.0.0.1:{server.server_port}"
                context = browser.new_context()
                page = context.new_page()
                errors = []
                page.on("pageerror", lambda error: errors.append(str(error)))

                def expect_profile_form():
                    panel = page.locator("#learn-panel")
                    if panel.get_attribute("open") is None:
                        panel.locator("summary").first.click()
                    form = page.locator("#profile-form")
                    if not form.is_visible():
                        panel.locator("#create-profile").click()
                    expect(form).to_be_visible()

                page.goto(url)
                page.get_by_label("Tên đăng nhập").fill(credentials["username"])
                page.get_by_label("Mật khẩu").fill(credentials["password"])
                page.get_by_role("button", name="Đăng nhập").click()
                guide_dialog = page.locator("#room-guide")
                expect(guide_dialog).to_be_visible()
                expect(guide_dialog.locator("#room-guide-step")).to_have_text("Khởi động và kết nối")
                guide_dialog.get_by_role("button", name="Đóng hướng dẫn").click()
                page.get_by_text("Đã kết nối", exact=True).first.wait_for()
                page.locator("#profile-select option", has_text="Funiki phòng khách").wait_for(state="attached")
                for index, query in enumerate(("bật điều hòa", "đặt 26 độ", "giảm 2 độ", "quạt vừa", "tắt điều hòa"), 1):
                    page.locator("#chat-input").fill(query)
                    page.locator("#send").click()
                    expect(page.locator("#messages").get_by_text("ESP32 đã phát hồng ngoại", exact=False)).to_have_count(index)
                    expect(page.locator("#send")).to_be_enabled()
                assert [c["action"] for c in esp.commands] == [
                    "power", "temperature", "adjust_temperature", "fan", "power"]
                assert esp.temp == 24 and not esp.power
                assert page.evaluate("document.documentElement.scrollWidth === window.innerWidth")
                page.set_viewport_size({"width": 390, "height": 844})
                before_help = len(esp.commands)
                page.locator("#chat-config-shortcut").click()
                guide = page.locator("#chat-config-guide")
                expect(guide.get_by_role("button", name="Học bằng remote", exact=True)).to_be_visible()
                guide.get_by_role("button", name="Kết nối Wi-Fi và API", exact=True).click()
                guide.get_by_role("button", name="Mở Kết nối thiết bị", exact=True).click()
                expect(page.locator("#settings-dialog")).to_be_visible()
                page.locator("#close-settings").click()
                guide.get_by_role("button", name="Các mục cấu hình", exact=True).click()
                guide.get_by_role("button", name="Tạo hồ sơ điều hòa", exact=True).click()
                guide.get_by_role("button", name="Tạo hồ sơ ngay", exact=True).click()
                assert len(esp.commands) == before_help
                page.locator("#chat-profile-shortcut").click()
                flow = page.locator("#chat-workflow")
                expect(flow.locator("#chat-profile-form")).to_be_visible()
                flow.locator('select[name="brand"]').select_option("Funiki")
                flow.locator('input[name="name"]').fill("Phòng ngủ")
                # Polling must preserve an in-progress form.
                page.wait_for_timeout(1200)
                expect(flow.locator('input[name="name"]')).to_have_value("Phòng ngủ")
                flow.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                expect(flow.get_by_role("button", name="Có", exact=True)).to_be_visible()
                expect(flow.get_by_role("button", name="Không", exact=True)).to_be_visible()
                flow.get_by_role("button", name="Không", exact=True).click()
                expect(flow.get_by_role("button", name="Máy đang tắt", exact=True)).to_be_enabled()
                before_help = len(esp.commands)
                flow.get_by_role("button", name="Cách hướng LED phát", exact=True).click()
                expect(guide).to_contain_text("TSAL6200")
                assert esp.phase == "discover_ready" and len(esp.commands) == before_help
                guide.get_by_role("button", name="Về bước đang làm", exact=True).click()
                for label in ("Máy đang tắt", "Phát thử ON", "Máy đã bật"):
                    flow.get_by_role("button", name=label, exact=True).click()
                expect_profile_form()
                assert [c["action"] for c in esp.commands[-5:]] == [
                    "setup_start", "remote_no", "discover_ready", "discover_try", "discover_yes"]
                page.locator("#chat-profile-shortcut").click()
                flow.locator('select[name="brand"]').select_option("Funiki")
                flow.locator('input[name="name"]').fill("Phòng ngủ")
                flow.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                # Reload while the ESP is asking about the remote.
                page.reload()
                page.locator("#chat-resume-learning").click()
                expect(flow.get_by_role("button", name="Có", exact=True)).to_be_visible()
                page.locator("#profile-select option", has_text="Funiki phòng khách").wait_for(state="attached")
                expect(page.locator(".workflow-instruction", has_text="Bạn còn remote đang điều khiển được")).to_have_count(1)
                page.locator("#chat-input").fill("Có")
                page.locator("#send").click()
                expect(flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True)).to_be_visible()
                assert esp.commands[-1]["action"] == "remote_yes"
                flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True).click()
                expect(flow.get_by_role("heading", name="Học lệnh bật", exact=True)).to_be_visible()
                flow.get_by_role("button", name="Dừng thiết lập", exact=True).click()
                expect_profile_form()
                assert [c["action"] for c in esp.commands[-4:]] == [
                    "setup_start", "remote_yes", "learn_ready", "cancel_setup"]
                page.locator("#chat-profile-shortcut").click()
                flow.locator('select[name="brand"]').select_option("Funiki")
                flow.locator('input[name="name"]').fill("Phòng làm việc")
                flow.get_by_role("button", name="Bắt đầu thiết lập", exact=True).click()
                flow.get_by_role("button", name="Có", exact=True).click()
                expect(flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True)).to_be_visible()
                expect(flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True)).to_be_enabled()
                assert esp.commands[-1]["action"] == "remote_yes"
                before_help = len(esp.commands)
                flow.get_by_role("button", name="Hướng dẫn chuẩn bị remote", exact=True).click()
                expect(guide).to_contain_text("26°C")
                assert esp.phase == "prepare" and len(esp.commands) == before_help
                guide.get_by_role("button", name="Về bước đang làm", exact=True).click()
                flow.get_by_role("button", name="Remote đã sẵn sàng", exact=True).click()
                expect(flow.get_by_role("heading", name="Học lệnh bật", exact=True)).to_be_visible()
                flow.get_by_role("button", name="Dừng thiết lập", exact=True).click()
                page.locator("#chat-help-shortcut").click()
                expect(page.locator("#messages")).to_contain_text("Bạn có thể thực hiện các bước ngay trong cuộc chat.")
                assert page.evaluate("document.documentElement.scrollWidth === window.innerWidth")
                assert page.locator("#messages").evaluate(
                    "el => el.scrollWidth <= el.clientWidth")
                assert not errors, errors
                print("PASS authenticated desktop chat, mobile layout, guided learning and discovery")
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == "__main__":
    run()
