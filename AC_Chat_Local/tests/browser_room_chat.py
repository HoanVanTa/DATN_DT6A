"""Room questions and automatic decisions in the real UI; isolated fakes only."""
from copy import deepcopy
import csv
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright
from app import Controller, make_server
from browser_multi import SmartIR
from people_service import room_occupancy


class DoorwayPeople:
    """A calibrated, initialized three-person room connected over Wi-Fi."""
    def __init__(self):
        self.state = {
            'connected': True, 'transport': 'wifi', 'usb_connected': False, 'port': None,
            'device_url': 'http://192.168.1.50:8080', 'received_frames': 100,
            'error': '', 'sensor': {'ready': True, 'message': 'ranging',
                'firmware': 'browser-test-only', 'alive': 1, 'driver_error': 0},
            'radar': {'status': 'occupied', 'boot_id': 'fake-sensor-boot', 'target': 2,
                      'stationary': {'distance_cm': 164, 'energy': 56},
                      'session': 1, 'revision': 1},
            'edge': {
                'quality': 'good', 'message': 'Dữ liệu thử trong kiểm thử trình duyệt',
                'fps': 5, 'valid_zones': 64, 'background_zones': 64,
                'background_mm': [2000] * 64, 'background_valid': [True] * 64,
                'in_view_count': 1, 'room_count': 3, 'room_valid': True,
                'entered': 2, 'exited': 0, 'gate_clear': True, 'room_revision': 1,
                'config': {'mode': 'doorway', 'axis': 'col', 'entry_low_to_high': True},
                'frame': {'boot_id': 'fake-sensor-boot', 'seq': 100, 't_ms': 20000,
                    'distance_mm': [2000] * 64, 'target_status': [5] * 64,
                    'nb_target_detected': [1] * 64},
            },
        }

    def request(self, path, body=None):
        if path == '/api/status':
            self.state['received_frames'] += 1
            self.state['edge']['frame']['seq'] += 1
            state = deepcopy(self.state)
            return 200, {**state, 'occupancy': room_occupancy(state)}
        return 404, {'error': 'Unsupported fake route'}

    def close(self):
        pass


def run():
    with tempfile.TemporaryDirectory() as tmp:
        esp = ThreadingHTTPServer(('127.0.0.1', 0), SmartIR)
        esp.commands, esp.phase, esp.sequence = [], 'idle', 1
        esp.temp, esp.power, esp.fan = 26, True, 0
        esp.selected_slot = 0
        esp.capabilities = {'backend': 'native', 'temp_min': 18, 'temp_max': 30,
                            'fan_mask': 15, 'generation': 1}
        controller = Controller(Path(tmp) / 'config.json')
        controller.config.update(mode='hardware', device_url=f'http://127.0.0.1:{esp.server_port}',
                                 api_key='test-key-12345678')
        server = make_server(0, controller)
        # This is the test-owned worker, never the user's live server.
        server.room.close()
        now = [100.0]
        server.room.clock = lambda: now[0]
        server.people = DoorwayPeople()
        for http in (esp, server):
            threading.Thread(target=http.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as p:
                browser = p.chromium.launch(channel='chrome', headless=True)
                page = browser.new_page(viewport={'width': 1440, 'height': 1000})
                errors = []
                page.on('pageerror', lambda error: errors.append(str(error)))
                url = f'http://127.0.0.1:{server.server_port}'
                page.goto(url)
                expect(page.locator('#summary-ac-badge')).to_have_text('Đã kết nối')

                def send(text):
                    page.locator('#chat-input').fill(text)
                    with page.expect_response(lambda r: r.url.endswith('/api/chat') and r.request.method == 'POST') as pending:
                        page.locator('#send').click()
                    reply = pending.value.json()
                    expect(page.locator('#send')).to_be_enabled()
                    return reply

                reply = send('cho tôi về nhiệt độ 22')
                assert reply['ok'], reply
                assert [(c['action'], c['value']) for c in esp.commands] == [('temperature', '22')]
                expect(page.locator('#temperature')).to_have_text('22')

                for shortcut, delta, temperature in [('down', '-1', '21'), ('up', '1', '22')]:
                    with page.expect_response(lambda r: r.url.endswith('/api/chat') and r.request.method == 'POST') as pending:
                        page.get_by_role('button', name='Giảm 1 độ' if shortcut == 'down' else 'Tăng 1 độ', exact=True).click()
                    assert pending.value.json()['ok']
                    expect(page.locator('#temperature')).to_have_text(temperature)
                    assert (esp.commands[-1]['action'], esp.commands[-1]['value']) == ('adjust_temperature', delta)

                assert page.locator('#setpoint-input').get_attribute('min') == '18'
                page.locator('#setpoint-input').fill('22')
                with page.expect_response(lambda r: r.url.endswith('/api/chat') and r.request.method == 'POST') as pending:
                    page.locator('#quick-setpoint button[type="submit"]').click()
                assert pending.value.json()['ok']
                assert (esp.commands[-1]['action'], esp.commands[-1]['value']) == ('temperature', '22')
                expect(page.locator('#climate-notifications')).to_contain_text('đặt điều hòa 22°C')

                page.locator('#fan-input').select_option('2')
                with page.expect_response(lambda r: r.url.endswith('/api/chat') and r.request.method == 'POST') as pending:
                    page.locator('#quick-fan button[type="submit"]').click()
                assert pending.value.json()['ok']
                assert (esp.commands[-1]['action'], esp.commands[-1]['value']) == ('fan', '2')
                expect(page.locator('#climate-notifications')).to_contain_text('Đặt quạt vừa')

                before = len(esp.commands)
                reply = send('phòng có bao nhiêu người')
                assert reply['ok'] and '3 người' in reply['message'], reply
                expect(page.locator('#messages')).to_contain_text('3 người')
                reply = send('thuật toán đếm người hoạt động thế nào')
                assert reply['ok'] and 'Thuật toán' in reply['message'], reply
                assert len(esp.commands) == before, 'A room question must not execute IR'

                page.locator('#people-tab').click()
                expect(page.locator('#tof-connection')).to_have_text('Đã kết nối Wi-Fi')
                expect(page.locator('#tof-usb-controls')).to_be_hidden()
                expect(page.locator('#tof-room-count')).to_have_text('3')
                expect(page.locator('#tof-room-badge')).to_have_text('Đã khởi tạo')
                expect(page.locator('#tof-room-detail')).to_contain_text('2 lượt vào · 0 lượt ra')
                expect(page.locator('#radar-room-status')).to_contain_text('vi chuyển động')
                expect(page.locator('#radar-target-details')).to_have_text('Vi chuyển động 164 cm · năng lượng 56/100')
                server.people.state['radar']['status'] = 'clear'
                server.people.state['radar']['stationary'] = None
                expect(page.locator('#radar-target-details')).to_be_hidden()
                expect(page.locator('#tof-room-badge')).to_have_text('Cần đối chiếu')
                page.locator('#doorway-open-setup').click()
                expect(page.locator('#tof-initialize-form')).to_be_visible()
                server.people.state['radar']['status'] = 'occupied'
                expect(page.locator('#tof-room-badge')).to_have_text('Đã khởi tạo')
                expect(page.locator('#tof-count-mode')).to_have_value('doorway')
                expect(page.locator('#tof-door-axis')).to_have_value('col')
                expect(page.locator('#tof-entry-direction')).to_have_value('true')
                # Non-default values verify synchronization, not just HTML defaults.
                server.people.state['edge']['config'].update(axis='row', entry_low_to_high=False)
                expect(page.locator('#tof-door-axis')).to_have_value('row')
                expect(page.locator('#tof-entry-direction')).to_have_value('false')
                expect(page.locator('#tof-axis')).to_have_value('row')
                expect(page.locator('#tof-divider')).to_have_class('tof-divider rows')

                legacy = server.people.state
                sr05 = deepcopy(legacy)
                sr05['sensor'].update(model='sr05', firmware='smartir-sr05-s3-1')
                sr05['edge'].update(valid_zones=2, background_zones=2, blocked_a=True, blocked_b=False)
                sr05['edge']['frame'] = {'type': 'sr05_frame', 'a_mm': 425, 'b_mm': 860,
                                         'seq': 100, 'boot_id': 'fake-sensor-boot', 't_ms': 20000}
                server.people.state = sr05
                expect(page.locator('#sr05-a-distance')).to_have_text('42,5 cm')
                expect(page.locator('#sr05-b-distance')).to_have_text('86,0 cm')
                expect(page.locator('#sr05-a-state')).to_have_text('Có vật cản')
                expect(page.locator('#doorway-direction')).to_have_text('A → B: vào · B → A: ra')
                expect(page.locator('#tof-direction-step')).to_be_hidden()
                expect(page.locator('#doorway-detail')).to_be_hidden()
                expect(page.locator('#summary-count-label')).to_have_text('người trong phòng')
                inline = page.locator('#door-count-settings #tof-baseline-step')
                expect(inline.locator('#tof-calibrate')).to_be_visible()
                expect(inline.locator('#sr05-baseline-guide')).to_contain_text('50 cm')
                sr05['edge'].update(background_zones=0, room_valid=False, quality='uncalibrated')
                expect(inline.locator('#tof-baseline-hint')).to_contain_text('A đang đo dưới 50 cm')
                page.locator('#doorway-open-setup').click()
                expect(inline.locator('#tof-empty')).to_be_focused()
                sr05['edge'].update(background_zones=2, room_valid=True, quality='good')
                page.set_viewport_size({'width': 390, 'height': 844})
                controls = [page.locator(f'#tof-{name}') for name in
                            ('initial-count', 'initial-confirm', 'initialize')]
                controls[0].fill('7')
                controls[1].check()
                expect(controls[2]).to_be_enabled()
                positions = [c.evaluate('el => el.getBoundingClientRect().top + window.scrollY') for c in controls]
                sr05.update(connected=False, error='Chưa nhận được dữ liệu mới. Kiểm tra nguồn điện và mạng Wi-Fi của bộ điều khiển.')
                expect(page.locator('#tof-connection')).to_have_text('Chờ kết nối Wi-Fi')
                expect(controls[2]).to_be_disabled()
                assert all(abs(c.evaluate('el => el.getBoundingClientRect().top + window.scrollY') - y) <= 1
                           for c, y in zip(controls, positions)), 'Live status moved the count confirmation controls'
                expect(controls[0]).to_have_value('7')
                expect(controls[1]).to_be_checked()
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                target = os.environ.get('SMARTIR_SCREENSHOT_DIR')
                if target:
                    Path(target).mkdir(parents=True, exist_ok=True)
                    page.locator('#doorway-setup summary').click()
                    page.screenshot(path=str(Path(target) / 'sr05-phone.png'), full_page=True)
                page.set_viewport_size({'width': 1440, 'height': 1000})
                server.people.state = legacy
                expect(page.locator('#sr05-zones')).to_be_hidden()
                assert len(esp.commands) == before
                assert not errors, errors
                page.locator('#control-tab').click()

                headers = {'X-Chat-Token': server.token, 'Origin': url}
                response = page.request.post(url + '/api/automation', headers=headers, data={
                    'policy': {'stable_seconds': 15, 'cooldown_seconds': 120,
                               'small_temp': 27, 'medium_temp': 26, 'large_temp': 25},
                    'enabled': True,
                })
                assert response.ok, response.text()
                with controller.lock:
                    server.room.tick()
                    now[0] += 14
                    server.room.tick()
                assert len(esp.commands) == before, 'Do not act before the stable-count delay'
                with controller.lock:
                    now[0] += 1
                    server.room.tick()
                assert len(esp.commands) == before + 1
                assert (esp.commands[-1]['action'], esp.commands[-1]['value']) == ('temperature', '26')
                event = next(e for e in server.room.snapshot()['events'] if e['kind'] == 'adjustment')
                decision = page.locator('#messages .room-event').filter(has_text=event['message'])
                expect(decision).to_have_count(1, timeout=15000)
                expect(page.locator('#temperature')).to_have_text('26')
                expect(page.locator('#climate-notifications')).to_contain_text('AUTO · Đặt 26 °C')
                expect(decision).to_contain_text('3 người')
                expect(decision).to_contain_text('26°C')
                history = page.locator('#automation-history-list')
                expect(history.locator('[data-kind="adjustment"]')).to_contain_text('3 người · 22°C → 26°C · ESP32 đã phát IR')
                expect(history.locator('[data-kind="occupancy"]')).to_contain_text('Cập nhật số người')
                with page.expect_download() as download:
                    page.locator('#automation-history-csv').click()
                with download.value.path().open(encoding='utf-8-sig', newline='') as exported:
                    rows = list(csv.DictReader(exported))
                row = next(row for row in rows if row['event'] == 'adjustment')
                assert (row['room_count'], row['target_c'], row['result']) == ('3', '26', 'ir_sent'), row

                # Repeated evaluations and frontend polls do not repeat the IR or chat entry.
                with controller.lock:
                    now[0] += 121
                    server.room.tick()
                expect(page.locator('#climate-notifications > *')).to_have_count(0, timeout=8000)
                expect(decision).to_have_count(1)
                assert len(esp.commands) == before + 1
                page.reload()
                expect(history.locator('[data-kind="adjustment"]')).to_have_count(1)
                page.set_viewport_size({'width': 390, 'height': 844})
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                assert page.locator('#messages').evaluate('el => el.scrollWidth <= el.clientWidth')
                target = os.environ.get('SMARTIR_SCREENSHOT_DIR')
                if target:
                    Path(target).mkdir(parents=True, exist_ok=True)
                    page.screenshot(path=str(Path(target) / 'room-chat-phone.png'), full_page=True)
                    page.set_viewport_size({'width': 1440, 'height': 1000})
                    page.screenshot(path=str(Path(target) / 'room-chat-desktop.png'), full_page=True)
                    page.set_viewport_size({'width': 390, 'height': 844})
                page.locator('#people-tab').click()
                expect(page.locator('#tof-room-count')).to_have_text('3')
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                assert not errors, errors
                browser.close()
                print('PASS natural 22°C request; grounded people/algorithm answers without IR; stable-count automation sends once and appears once in chat; mobile overflow; fake ESP/sensor only')
        finally:
            for http in (server, esp):
                http.shutdown()
                http.server_close()


if __name__ == '__main__':
    run()
