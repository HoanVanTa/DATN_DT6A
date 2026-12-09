"""Replay the native SR05/AUTO scenario across the real ESP32 HTTP and web boundaries."""
import csv
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
from pathlib import Path
import sys
import tempfile
import threading
from urllib.parse import parse_qs, urlsplit

from playwright.sync_api import expect, sync_playwright

from app import Controller, make_server
from room_control import DEFAULTS


class ScenarioBoard(BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def reply(self, payload, status=200):
        encoded = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)

    def auto(self, stage):
        return {'enabled': self.server.enabled, 'reason': stage['reason'],
                'room_count': stage['auto_count'], 'target_temperature': stage['target'],
                'adaptive_cooling': stage.get('adaptive_cooling', False),
                'occupancy_priority': stage.get('occupancy_priority', False),
                'temperature_cooldown_seconds': stage.get('temperature_cooldown_seconds'),
                'manual_handoff_cooldown_seconds': stage.get('manual_handoff_cooldown_seconds'),
                'wait_seconds': stage['wait_seconds'], 'policy': self.server.policy}

    def do_GET(self):
        board = self.server
        if board.offline:
            return self.reply({'message': 'Gián đoạn Wi-Fi mô phỏng'}, 503)
        assert self.headers.get('X-AC-Key') == 'scenario-test-key'
        path = urlsplit(self.path).path
        stage = board.stages[board.stage]
        if path == '/api/status':
            conditions = {'status': 'ok', 'temperature_c': board.room_temperature, 'humidity_pct': 46,
                          'advice': 'hand_test' if board.hand_test else 'waiting_count'}
            conditions.update(stage.get('room_conditions', {}))
            return self.reply({
                'firmware': 'smartir-multi-ac-chat-1', 'boot_id': 'scenario-boot',
                'storage_ready': True, 'phase': 'idle', 'configuring': False,
                'door_auto': self.auto(stage),
                'room_conditions': conditions,
                'capabilities': {'backend': 'native', 'temp_min': 17, 'temp_max': 30, 'fan_mask': 15, 'generation': 1},
                'state': {'slot': 0, 'profile': 'Máy thử SR05', 'power': stage['power'],
                          'temperature': stage['temperature'], 'fan': 0},
                'tx': {'sequence': stage['tx'], 'completed': bool(stage['tx']), 'power': stage['power']},
                'event': {'code': 'DOOR_AUTO_IR_SENT' if stage['tx'] else 'READY',
                          'sequence': stage['tx'], 'step': 'idle', 'message': ''},
            })
        if path == '/api/profiles':
            return self.reply({'profiles': [{'slot': 0, 'name': 'Máy thử SR05', 'generation': 1}]})
        if path == '/api/board/passages':
            query = parse_qs(urlsplit(self.path).query)
            events = board.passages[query['mode'][0]]
            before = int(query['before'][0])
            if before and board.fail_older_passages:
                return self.reply({'ready': False}, 503)
            selected = [event for event in events if not before or event['id'] < before]
            return self.reply({'ready': True, 'events': selected[:24],
                               'entered': sum(event['kind'] == 'in' for event in events),
                               'exited': sum(event['kind'] == 'out' for event in events),
                               'next_before': selected[23]['id'] if len(selected) > 24 else 0})
        if path == '/api/people':
            with board.frames_lock:
                board.frames += 1
                seq = board.frames
            timestamp = seq * 150
            radar_present = stage.get('radar_present', board.hand_test or stage['room'] > 0)
            return self.reply({
                't_ms': timestamp,
                'sensor': {'type': 'sensor_status', 'boot_id': 'scenario-boot', 'model': 'sr05',
                           'firmware': 'smartir-sr05-s3-1', 'sample_hz': 10, 'ready': True,
                           'message': 'ranging' if stage['a_mm'] else 'check_sr05_echo'},
                'frames': [{'type': 'sr05_frame', 'boot_id': 'scenario-boot', 'seq': seq,
                            't_ms': timestamp, 'a_mm': stage['a_mm'], 'b_mm': stage['b_mm']}],
                'radar': {'type': 'radar_frame', 'boot_id': 'scenario-boot', 'seq': seq,
                           't_ms': timestamp, 'revision': stage['revision'],
                           'present': radar_present, 'target': stage.get('radar_target', int(radar_present or 0))},
                'edge': {'quality': 'good' if stage['a_mm'] else 'low_quality',
                          'hand_test': board.hand_test,
                         'room_count': stage['room'] if stage['room_valid'] else None,
                          'last_room_count': stage['room'] if stage['room'] >= 0 else None,
                          'room_issue': stage['room_issue'],
                         'room_valid': stage['room_valid'], 'gate_clear': stage['gate_clear'],
                         'doorway_pending': stage.get('doorway_pending', False),
                         'doorway_follow_ms': stage.get('doorway_follow_ms'),
                         'entered': stage['entered'], 'exited': stage['exited'],
                         'room_revision': stage['revision'], 'valid_zones': 2 if stage['a_mm'] else 1,
                         'background_zones': stage.get('background_zones', 2), 'events': [],
                         'baseline_optional': stage.get('occupancy_priority', False),
                          'passage_history': stage.get('passage_history', False),
                         'config': {'mode': 'doorway', 'axis': 'col', 'entry_low_to_high': True}},
            })
        return self.reply({'message': 'Endpoint unexpected'}, 404)

    def do_POST(self):
        board = self.server
        assert self.headers.get('X-AC-Key') == 'scenario-test-key'
        fields = {key: values[0] for key, values in parse_qs(
            self.rfile.read(int(self.headers['Content-Length'])).decode()).items()}
        board.posts.append((self.path, fields))
        if self.path == '/api/people' and fields == {'action': 'initialize', 'number': '0'}:
            board.stage = 'empty'
            return self.reply({'ok': True})
        if self.path == '/api/people' and fields == {'action': 'initialize', 'number': '2'}:
            board.stage = 'count_confirmed'
            return self.reply({'ok': True})
        if self.path == '/api/door-auto':
            assert fields['boot_id'] == 'scenario-boot'
            if 'enabled' in fields:
                board.enabled = fields['enabled'] == 'true'
            board.policy = {key: (fields[key] == 'true' if type(value) is bool else int(fields[key]))
                            if key in fields else value for key, value in board.policy.items()}
            return self.reply(self.auto(board.stages[board.stage]))
        return self.reply({'message': 'The web must not send IR commands when AUTO runs on the board'}, 409)


def run(trace, report):
    stages = {entry['stage']: entry for entry in map(json.loads, trace.read_text(encoding='utf-8').splitlines())}
    with tempfile.TemporaryDirectory() as tmp:
        board = ThreadingHTTPServer(('127.0.0.1', 0), ScenarioBoard)
        board.stages, board.stage = stages, 'ready'
        board.enabled, board.offline, board.frames = False, False, 0
        board.hand_test = False
        board.fail_older_passages = False
        board.room_temperature = 32
        board.posts, board.frames_lock = [], threading.Lock()
        board.passages = {
            'doorway': [{'id': i, 'kind': 'in' if i % 2 and i != 1 else 'out', 'count': i,
                         'epoch': 1796578680 + i * 60} for i in range(53, 0, -1)],
            'hand': [{'id': 1, 'kind': 'in', 'count': 1, 'epoch': 0}],
        }
        board.policy = {**DEFAULTS, 'empty_off': True}
        ctl = Controller(Path(tmp) / 'config.json')
        ctl.config.update(mode='hardware', device_url=f'http://127.0.0.1:{board.server_port}',
                          api_key='scenario-test-key')
        web = make_server(0, ctl)
        for server in (board, web):
            threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            url = f'http://127.0.0.1:{web.server_port}'
            with sync_playwright() as p:
                browser = p.chromium.launch(channel='chrome', headless=True)
                page = browser.new_page(viewport={'width': 1440, 'height': 1000})
                errors = []
                page.on('pageerror', lambda error: errors.append(str(error)))
                page.goto(url)
                expect(page.locator('#monitor-rtt')).to_contain_text(' ms')
                expect(page.locator('#monitor-errors')).to_have_text('0')
                page.locator('#people-tab').click()
                expect(page.locator('#sr05-a-distance')).to_have_text('85,0 cm')
                page.locator('#door-count-settings > summary').click()
                expect(page.locator('#tof-baseline-step')).to_be_visible()
                page.locator('#tof-initial-confirm').check()
                page.locator('#tof-initialize').click()
                expect(page.locator('#tof-room-count')).to_have_text('0')
                page.locator('#control-tab').click()
                page.locator('.auto-policy summary').click()
                page.locator('#auto-small-max').fill('1')
                page.locator('#automation-save').click()
                expect(page.locator('#auto-band-small')).to_have_text('1 người')
                page.locator('#automation-toggle').click()
                expect(page.locator('#automation-badge')).to_have_text('Đang bật')
                expect(page.locator('#automation-toggle')).to_have_attribute('aria-pressed', 'true')
                expect(page.locator('#automation-manual')).to_have_attribute('aria-pressed', 'false')
                assert board.policy == {**DEFAULTS, 'small_max': 1, 'empty_off': True}

                history = page.locator('#automation-history-list [data-kind="adjustment"]')
                counts = []
                for name, count, power, temperature, commands in (
                    ('first_wait', 1, False, 28, 0),
                    ('first_auto', 1, True, 27, 1),
                    ('second_wait', 2, True, 27, 1),
                    ('second_auto', 2, True, 26, 2),
                    ('empty_wait', 0, True, 26, 2),
                    ('empty_off', 0, False, 26, 3),
                ):
                    board.stage = name
                    page.locator('#people-tab').click()
                    expect(page.locator('#tof-room-count')).to_have_text(str(count))
                    expect(page.locator('#doorway-total-in')).to_have_text(str(stages[name]['entered']))
                    expect(page.locator('#doorway-total-out')).to_have_text(str(stages[name]['exited']))
                    page.locator('#control-tab').click()
                    expect(page.locator('#temperature')).to_have_text(str(temperature))
                    expect(page.locator('#power-label')).to_have_text('Yêu cầu bật' if power else 'Yêu cầu tắt')
                    expect(history).to_have_count(commands)
                    if name == 'first_auto':
                        expect(page.locator('#climate-notifications')).to_contain_text('AUTO · Bật điều hòa ở 27 °C')
                    counts.append(count)

                board.offline = True
                expect(page.locator('#monitor-link')).to_have_text('Mất kết nối')
                expect(page.locator('#monitor-rtt')).to_have_text('—')
                assert int(page.locator('#monitor-errors').text_content()) > 0
                offline = page.request.get(url + '/api/people/status').json()
                assert offline['edge']['room_valid'] is False
                board.offline = False
                expect(page.locator('#monitor-link')).to_have_text('Đã kết nối')
                expect(history).to_have_count(3)

                board.stage = 'echo_brief'
                page.locator('#people-tab').click()
                expect(page.locator('#sr05-a-state')).to_have_text('Không có echo hợp lệ')
                expect(page.locator('#tof-room-badge')).to_have_text('Chờ tín hiệu A/B')
                expect(page.locator('#tof-room-count')).to_have_text('0')
                board.stage = 'echo_loss'
                expect(page.locator('#tof-room-badge')).to_have_text('Cần xác nhận lại')
                expect(page.locator('#tof-room-count')).to_have_text('0')
                expect(page.locator('#tof-room-detail')).to_contain_text('số cuối trước khi gián đoạn')
                board.stage = 'empty_off'
                board.hand_test = True
                expect(page.locator('#radar-room-status')).to_contain_text('LD2410C · Có người')
                expect(page.locator('#tof-room-count')).to_have_text('0')
                expect(page.locator('#tof-baseline-step')).to_be_hidden()
                expect(page.locator('#room-advice-value')).to_have_text('Chờ số người mô phỏng')
                expect(page.locator('#use-room-advice')).to_be_hidden()

                board.stages['hand_warm'] = {**board.stages['empty_off'], 'room': 2}
                board.stage = 'hand_warm'
                expect(page.locator('#room-advice-value')).to_have_text('COOL 26°C')
                expect(page.locator('#room-advice-detail')).to_have_text('Mức đặt cho 2 người.')
                page.locator('#setpoint-input').fill('22')
                page.get_by_role('button', name='Dùng 26°C').click()
                expect(page.locator('#setpoint-input')).to_have_value('26')
                board.room_temperature = 26
                expect(page.locator('#room-advice-value')).to_have_text('Phòng đã đủ mát')
                expect(page.locator('#use-room-advice')).to_be_hidden()
                expect(page.locator('#automation-adjustments')).to_be_hidden()

                board.stages['crowded_hot'] = {**board.stages['empty_off'], 'room': 8, 'target': 23,
                    'adaptive_cooling': True, 'room_conditions': {'temperature_c': 32,
                    'people': 8, 'target_c': 23, 'base_c': 25, 'advice': 'cool'}}
                board.stage = 'crowded_hot'
                expect(page.locator('#automation-title')).to_have_text('Tự động theo số người và nhiệt độ')
                expect(page.locator('#automation-adaptive-note')).to_contain_text('AUTO đang tính 23°C')
                expect(page.locator('#room-advice-value')).to_have_text('COOL 23°C')
                expect(page.locator('#room-advice-detail')).to_contain_text('8 người · phòng 32°C')
                expect(page.locator('#setup-next-detail')).to_contain_text('Đặt 23°C cho 8 người')
                expect(page.locator('#automation-adjustments')).to_be_visible()
                preview = page.locator('#auto-crowd-preview')
                expect(preview).to_contain_text('5 người → 25°C · 6–8 người → 24°C · từ 9 người → 23°C')
                expect(page.locator('#auto-trial-timing')).to_contain_text('2 giây để ổn định, cách 5 giây')
                page.locator('#auto-medium-max').fill('5')
                page.locator('#auto-large-temp').fill('26')
                expect(preview).to_contain_text('6 người → 26°C · 7–9 người → 25°C · từ 10 người → 24°C')
                assert board.policy['medium_max'] == 4 and board.policy['large_temp'] == 25
                page.locator('#auto-medium-max').fill('4')
                page.locator('#auto-large-temp').fill('25')

                guide = page.locator('#room-guide')
                guide_button = page.get_by_role('button', name='Hướng dẫn', exact=True)
                guide_button.click()
                guide.get_by_role('link', name='Xem kết nối bộ điều khiển').click()
                expect(page.locator('#device-connection')).to_have_attribute('open', '')
                guide_button.click()
                for step, (title, target) in enumerate((
                    ('Khởi động và kết nối', 'device-connection'),
                    ('Chọn hoặc tạo hồ sơ', 'learn-panel'),
                    ('Lấy nền cửa trống', 'door-count-settings'),
                    ('Điều khiển điều hòa', 'control-view'),
                    ('Bật AUTO', 'automation-title'),
                    ('Theo dõi và xem lịch sử', 'activity-history'),
                ), 1):
                    expect(guide.locator('#room-guide-progress')).to_have_text(f'Bước {step} / 6')
                    expect(guide.locator('#room-guide-step')).to_have_text(title)
                    expect(guide.locator('#room-guide-link')).to_have_attribute('href', f'#{target}')
                    if target == 'door-count-settings':
                        expect(guide.locator('#room-guide-text')).to_contain_text('Về chế độ đếm qua cửa')
                        expect(guide.locator('#room-guide-text')).to_contain_text('xác nhận số người')
                    guide.locator('#room-guide-next').click()
                expect(guide).to_be_hidden()

                board.stages['count_unset'] = {**board.stages['ready'], 'occupancy_priority': True, 'temperature_cooldown_seconds': 10,
                    'manual_handoff_cooldown_seconds': 10,
                    'adaptive_cooling': True, 'background_zones': 0, 'radar_present': False}
                board.stages['count_confirmed'] = {**board.stages['count_unset'], 'room': 2, 'room_valid': True,
                    'room_conditions': {'temperature_c': 32.3, 'people': 2, 'target_c': 25, 'base_c': 26, 'advice': 'cool'}}
                board.enabled, board.hand_test, board.stage = False, False, 'count_unset'
                page.locator('#people-tab').click()
                expect(page.locator('#tof-baseline-title')).to_have_text('Kiểm tra cửa trống (tùy chọn)')
                expect(page.locator('#automation-toggle')).to_be_disabled()
                expect(page.locator('#control-mode-setup')).to_be_visible()
                page.locator('#doorway-open-setup').click()
                page.locator('#tof-initial-count').fill('2')
                page.locator('#tof-initial-confirm').check()
                page.locator('#tof-initialize').click()
                expect(page.locator('#tof-room-count')).to_have_text('2')
                expect(page.locator('#room-advice-value')).to_have_text('COOL 25°C')
                expect(page.locator('#room-advice-detail')).to_contain_text('2 người · phòng 32,3°C · mức cơ sở 26°C')
                page.locator('#control-tab').click()
                expect(page.locator('#automation-badge')).to_have_text('Điều khiển tay')
                table = page.locator('.auto-occupancy-table')
                expect(table.get_by_role('row').filter(has_text='6–8 người')).to_have_text('6–8 người24°C23°C')
                expect(table.get_by_role('row').filter(has_text='Từ 9 người')).to_have_text('Từ 9 người23°C23°C')
                expect(page.locator('#auto-trial-timing')).to_contain_text('ít nhất 10 giây')
                expect(page.locator('#auto-trial-timing')).to_contain_text('Khi chuyển từ tay sang AUTO')
                expect(page.locator('#automation-manual')).to_have_attribute('aria-pressed', 'true')
                page.locator('#auto-stable').fill('5')
                page.locator('#automation-save').click()
                expect(page.locator('#automation-message')).to_have_text('Đã lưu quy tắc.')
                assert 'enabled' not in board.posts[-1][1] and not board.enabled
                assert board.policy['stable_seconds'] == 5
                board.stages['radar_settling_three'] = {**board.stages['count_confirmed'], 'room': 3,
                    'radar_present': None, 'radar_target': 2}
                board.stage = 'radar_settling_three'
                expect(page.locator('#automation-sensor-status')).to_contain_text('Đang dùng số đếm A/B (3 người)')
                board.stages['waiting_for_other_zone'] = {**board.stages['count_confirmed'], 'doorway_pending': True,
                    'gate_clear': True, 'doorway_follow_ms': 15000}
                board.stage = 'waiting_for_other_zone'
                page.locator('#people-tab').click()
                expect(page.locator('#doorway-state')).to_have_text('Đã nhận một mắt. Chờ mắt còn lại, tối đa 15 giây.')
                page.locator('#control-tab').click()
                board.stages['count_pending'] = {**board.stages['count_confirmed'],
                    'room': 0, 'radar_present': True, 'gate_clear': False, 'doorway_pending': True}
                board.stage = 'count_pending'
                expect(page.locator('#automation-sensor-status')).to_contain_text('Đếm qua cửa · Đang chốt lượt A/B')
                expect(page.locator('#setup-next-detail')).to_contain_text('Có thể bật AUTO ngay')
                expect(page.locator('#automation-toggle')).to_be_enabled()
                board.stages['count_radar'] = {**board.stages['count_confirmed'],
                    'room': 0, 'radar_present': True}
                board.stage = 'count_radar'
                expect(page.locator('#automation-sensor-status')).to_contain_text('A/B đang đếm 0 và radar thấy người')
                expect(page.locator('#setup-next')).to_have_text('Bật tự động')
                expect(page.locator('#automation-toggle')).to_be_enabled()
                board.stage = 'count_confirmed'
                board.hand_test = True
                expect(page.locator('#auto-trial-timing')).to_contain_text('2 giây xác nhận')
                expect(page.locator('#power-label')).to_have_text('Yêu cầu tắt')
                page.locator('#automation-toggle').click()
                expect(page.locator('#automation-badge')).to_have_text('AUTO đang điều khiển')
                page.locator('#automation-manual').click()
                expect(page.locator('#automation-manual')).to_have_attribute('aria-pressed', 'true')
                expect(page.locator('#automation-toggle')).to_have_attribute('aria-pressed', 'false')
                assert board.posts[-1][1]['enabled'] == 'false'
                page.locator('#automation-toggle').click()
                expect(page.locator('#automation-badge')).to_have_text('AUTO đang điều khiển')
                assert board.posts[-1][1]['enabled'] == 'true'
                expect(page.locator('#room-advice-detail')).to_contain_text('AUTO dùng mức này')
                expect(page.locator('#use-room-advice')).to_be_hidden()
                board.stages['cooldown_wait'] = {**board.stages['count_confirmed'], 'target': 25,
                    'wait_seconds': 120, 'reason': 'Đang chờ đủ thời gian giữa hai lệnh IR.'}
                board.stage = 'cooldown_wait'
                expect(page.locator('#automation-adaptive-note')).to_have_text('Mục tiêu AUTO 25°C · Đang chờ phát IR.')
                expect(page.locator('#automation-reason')).to_contain_text('Còn 120 giây')
                expect(page.locator('.setpoint-label')).to_have_text('Mức nhiệt đã gửi')

                board.stages['saved_passages'] = {**board.stages['count_confirmed'], 'passage_history': True}
                board.stage, board.hand_test = 'saved_passages', False
                page.locator('#people-tab').click()
                totals = page.locator('#doorway-history-totals')
                scroll = page.locator('#doorway-history-scroll')
                retry = page.locator('#doorway-history-retry')
                room_counts = page.locator('#doorway-events td:nth-child(2)')
                expect(totals).to_contain_text('26 lượt vào · 27 lượt ra')
                expect(room_counts).to_have_text([str(i) for i in range(53, 29, -1)])
                page.set_viewport_size({'width': 375, 'height': 812})
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                height = scroll.bounding_box()['height']
                assert height <= 268 and scroll.evaluate('el => el.scrollHeight > el.clientHeight')
                scroll.hover()
                page_y = page.evaluate('window.scrollY')
                page.mouse.wheel(0, 120)
                assert scroll.evaluate('''async el => {
                    const deadline = performance.now() + 1500;
                    while (el.scrollTop < 100 && performance.now() < deadline) {
                        await new Promise(requestAnimationFrame);
                    }
                    return el.scrollTop >= 100;
                }''')
                assert page.evaluate('window.scrollY') == page_y
                header_y = scroll.locator('th').first.bounding_box()['y']
                assert abs(header_y - scroll.bounding_box()['y']) < 1

                board.fail_older_passages = True
                scroll.press('End')
                expect(retry).to_be_visible()
                expect(room_counts).to_have_count(24)
                board.fail_older_passages = False
                retry.click()
                expect(room_counts).to_have_text([str(i) for i in range(53, 5, -1)])
                expect(retry).to_be_hidden()
                previous_top = scroll.evaluate('el => { el.scrollTop = el.scrollHeight; return el.scrollTop; }')
                expect(room_counts).to_have_text([str(i) for i in range(53, 0, -1)])
                assert scroll.bounding_box()['height'] == height
                assert scroll.evaluate('el => el.scrollTop') == previous_top
                board.passages['doorway'].insert(0, {'id': 54, 'kind': 'out', 'count': 54, 'epoch': 1796581920})
                scroll.press('Home')
                expect(room_counts).to_have_text([str(i) for i in range(54, 0, -1)])
                expect(totals).to_contain_text('26 lượt vào · 28 lượt ra')

                page.set_viewport_size({'width': 1440, 'height': 1000})
                page.reload()
                page.locator('#people-tab').click()
                expect(room_counts).to_have_count(24)
                scroll.press('End')
                expect(room_counts).to_have_count(48)
                board.hand_test = True
                expect(totals).to_contain_text('1 lượt vào · 0 lượt ra')
                assert scroll.evaluate('el => el.scrollTop') == 0
                expect(page.locator('#doorway-events td').nth(2)).to_have_text('Chưa đồng bộ giờ')
                assert page.request.get(url + '/api/passage-history?mode=bad').status == 400

                page.locator('#control-tab').click()
                expect(history).to_have_count(3)
                for width in (390, 768):
                    page.set_viewport_size({'width': width, 'height': 844})
                    assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
                    guide_button.click()
                    close = guide.get_by_role('button', name='Đóng hướng dẫn')
                    button_box, icon_box = close.bounding_box(), close.locator('svg').bounding_box()
                    title_box = guide.locator('#room-guide-title').bounding_box()
                    assert abs((icon_box['x'] - button_box['x']) - (button_box['width'] - icon_box['width']) / 2) < 1
                    assert abs((icon_box['y'] - button_box['y']) - (button_box['height'] - icon_box['height']) / 2) < 1
                    assert abs((button_box['y'] - title_box['y']) - (title_box['height'] - button_box['height']) / 2) < 1
                    close.click()
                    expect(guide).to_be_hidden()
                assert not errors, errors
                browser.close()

            assert [path for path, _fields in board.posts] == [
                '/api/people', '/api/door-auto', '/api/door-auto',
                    '/api/people', '/api/door-auto', '/api/door-auto',
                    '/api/door-auto', '/api/door-auto'], board.posts
            csv_text = web.room.history.export_csv().decode('utf-8-sig')
            rows = [row for row in csv.DictReader(io.StringIO(csv_text)) if row['event'] == 'adjustment']
            assert [(r['source'], r['room_count_at_poll'], r['command'], r['target_c'], r['tx_sequence']) for r in rows] == [
                ('esp32', '1', 'set_temperature', '27.0', '1'),
                ('esp32', '2', 'set_temperature', '26.0', '2'),
                ('esp32', '0', 'power_off', '', '3'),
            ]
            # A new web process sees the most recent board event again.
            web.room.board_tx_observed = None
            ctl.status()
            assert csv_text == web.room.history.export_csv().decode('utf-8-sig')
            if report:
                report.parent.mkdir(parents=True, exist_ok=True)
                report.write_text(json.dumps({'simulation': True, 'room_counts': counts,
                    'native_scenario': list(stages.values()), 'observed_automation': rows,
                    'wifi_recovery': True, 'echo_loss_hold': True, 'web_ir_posts': 0},
                    ensure_ascii=False, indent=2), encoding='utf-8')
            print('PASS SR05 → ESP32 AUTO → HTTP → web: 0 → 1 (ON 27°C) → 2 (26°C) → 0 (OFF); Wi-Fi and echo loss; history/CSV')
        finally:
            for server in (web, board):
                server.shutdown()
                server.server_close()


if __name__ == '__main__':
    run(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else None)
