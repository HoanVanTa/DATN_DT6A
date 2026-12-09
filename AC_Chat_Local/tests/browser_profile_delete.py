"""Profile deletion UX and decoded fan feedback, using a simulated ESP32 only."""
from http.server import ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from browser_multi import SmartIR
from app import Controller, make_server


class DeleteSmartIR(SmartIR):
    def advance_setup(self, action):
        assert action == "delete"
        fields = self.server.commands[-1]
        row = next(row for row in self.server.profiles if row["slot"] == int(fields["slot"]))
        assert row["name"] == fields["name"] and row["generation"] == int(fields["value"])
        self.server.profiles.remove(row)
        if self.server.selected_slot == row["slot"]:
            self.server.selected_slot = -1


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(("127.0.0.1", 0), DeleteSmartIR)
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
                    esp.commands, esp.phase, esp.sequence = [], "idle", 1
                    esp.temp, esp.power, esp.selected_slot = 26, False, 1
                    esp.profiles = [{"slot": 0, "name": "12", "generation": 4},
                                    {"slot": 1, "name": "NHA HOAN", "generation": 2}]
                    esp.capture, esp.learning_fan = {}, 0
                    page = browser.new_page(viewport={"width": width, "height": height})
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(f"http://127.0.0.1:{server.server_port}")
                    page.locator('#learn-panel > summary').click()
                    delete = page.locator('#delete-profile')
                    expect(delete).to_be_enabled()
                    delete.click()
                    dialog = page.locator('#delete-profile-dialog')
                    expect(dialog).to_be_visible()
                    expect(dialog).to_contain_text('NHA HOAN')
                    assert esp.commands == []
                    page.locator('#cancel-delete-profile').click()
                    expect(dialog).to_be_hidden()
                    assert esp.commands == []
                    delete.click()
                    esp.profiles[1]['generation'] = 3
                    page.locator('#confirm-delete-profile').click()
                    expect(page.locator('#delete-profile-error')).to_contain_text('đã thay đổi')
                    assert esp.commands == []
                    page.locator('#cancel-delete-profile').click()
                    page.locator('#refresh-profiles').click()
                    expect(delete).to_be_enabled()
                    # Deletion is also available directly in the chat's picker.
                    page.locator('#manage-profiles').click()
                    page.locator('#chat-workflow').get_by_role('button', name='Xóa hồ sơ này', exact=True).click()
                    expect(dialog).to_be_visible()
                    assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                    page.locator('#confirm-delete-profile').evaluate('(button) => { button.click(); button.click(); }')
                    expect(dialog).to_be_hidden()
                    expect(page.locator('#messages')).to_contain_text('Đã xóa hồ sơ “NHA HOAN”')
                    assert len(esp.commands) == 1 and esp.commands[0]['action'] == 'delete'
                    assert esp.profiles == [{"slot": 0, "name": "12", "generation": 4}]
                    # A new guided capture displays its actual decoded fan.
                    esp.phase, esp.event_step = 'temp_up_1', 'temp_up_1'
                    esp.event_code, esp.event_message = 'LEARN_PROMPT', 'Cần 27°C.'
                    esp.learning_fan, esp.learning_expected_fan = 2, 2
                    esp.capture = {'semantic': True, 'decoded': {'power': True, 'temperature': 26,
                                   'fan': 2, 'cool': True, 'celsius': True}}
                    page.reload()
                    page.locator('#chat-resume-learning').click()
                    flow = page.locator('#chat-workflow')
                    expect(flow.locator('.remote-setup')).to_contain_text('Quạt VỪA')
                    expect(flow.locator('.capture-observation')).to_contain_text('26°C, quạt VỪA')
                    expect(delete).to_be_disabled()
                    assert len(esp.commands) == 1 and not errors
                    page.close()
                browser.close()
            print('PASS desktop/phone: delete from chat/sidebar, cancel, stale generation, double click, preserve other profile, decoded Medium fan; mock only, no IR')
        finally:
            server.shutdown(); server.server_close()
            esp.shutdown(); esp.server_close()


if __name__ == '__main__':
    run()
