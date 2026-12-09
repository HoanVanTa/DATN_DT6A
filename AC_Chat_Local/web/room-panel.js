'use strict';

(() => {
  const el = id => document.getElementById(id);
  const setText = (id, value) => {
    if (el(id).textContent !== value) el(id).textContent = value;
  };
  let latest = null;
  let latestPeople = null;
  let lastBoardTx = null;
  let passageFeed = null;
  let saving = false;
  let dirty = false;
  const seenEvents = new Set();
  const historyDate = new Intl.DateTimeFormat('vi-VN', {
    dateStyle: 'short', timeStyle: 'medium', timeZone: 'Asia/Ho_Chi_Minh',
  });
  let historyLoading = false, historyKey = '', historyFetchedAt = 0, newestEvent = '';
  const number = new Intl.NumberFormat('vi-VN', {maximumFractionDigits: 1});

  const roomSensorLabels = {
    waiting: 'Chờ số đo đầu tiên từ DHT11',
    read_failed: 'Chưa đọc được DHT11 · Kiểm tra dây DATA ở GPIO15',
    task_failed: 'Cảm biến DHT11 chưa khởi tạo được',
    stale: 'Đang chờ số đo mới từ DHT11',
  };

  const roomAdviceLabels = {
    waiting_count: ['Chờ số người', 'Xác nhận số người thực tế trong mục Đếm người.'],
    waiting_door: ['Chờ cửa trống', 'Gợi ý sẽ cập nhật khi lượt qua cửa kết thúc.'],
    waiting_radar: ['Chờ xác nhận phòng trống', 'A/B báo 0. Radar sẽ xác nhận phòng trống trước khi AUTO tắt máy.'],
    count_conflict: ['Cần đối chiếu số người', 'Radar phát hiện hiện diện. Kiểm tra và xác nhận lại số người.'],
    vacant: ['Phòng đang trống', 'Gợi ý làm mát sẽ xuất hiện khi có người.'],
    hand_test: ['Chờ số người mô phỏng', 'Gợi ý sẽ hiện khi có người mô phỏng và cả hai mắt A/B đã trống.'],
  };

  function renderConditions(data) {
    const readings = data?.online ? data.room_conditions : null;
    const hasReading = readings?.status === 'ok' && Number.isFinite(readings.temperature_c) &&
      Number.isFinite(readings.humidity_pct);
    const status = readings?.status;
    const sensorText = hasReading ? 'Đo bằng DHT11' : roomSensorLabels[status] ||
      (data?.config?.mode === 'simulation' ? 'Phiên mô phỏng · Chưa có số đo phòng' :
        data?.online ? 'ESP32 chưa gửi số đo phòng' : 'Chờ kết nối ESP32');
    el('room-sensor-state').parentElement.dataset.state =
      ['read_failed', 'task_failed', 'stale'].includes(status) ? 'problem' : '';
    setText('room-temperature', hasReading ? number.format(readings.temperature_c) : '—');
    setText('room-humidity', hasReading ? number.format(readings.humidity_pct) : '—');
    setText('room-sensor-state', sensorText);

    let {advice, target_c: target, people: count} = readings || {};
    const bench = advice === 'hand_test';
    if (bench && hasReading && latestPeople?.edge?.hand_test === true &&
        latestPeople.device_url === data.config?.device_url && benchGateReady(latestPeople)) {
      count = latestPeople.edge.room_count;
      target = Number.isInteger(count) && count > 0 ? temperatureForPeople(count, latest?.policy) : null;
      // Use the board's cooling margin with the displayed room temperature.
      if (Number.isInteger(target)) advice = readings.temperature_c > target + 0.5 ? 'cool' : 'comfortable';
    }
    const canRecommend = Number.isInteger(target) && Number.isInteger(count);
    const cool = canRecommend && advice === 'cool';
    const hasPriority = data?.automation?.occupancy_priority === true;
    const automatic = (latest ?? data?.automation)?.enabled === true;
    let summary = 'Chờ nhiệt độ phòng';
    let detail = 'Cần số đo DHT11 hợp lệ để gợi ý mức làm mát.';
    const inputs = canRecommend && Number.isInteger(readings.base_c)
      ? [`${number.format(count)} người`,
        hasReading ? `phòng ${number.format(readings.temperature_c)}°C` : 'chưa có nhiệt độ phòng',
        `mức cơ sở ${readings.base_c}°C`].join(' · ') + '.' : '';
    if (cool) {
      summary = `COOL ${target}°C`;
      detail = inputs || `Mức đặt cho ${number.format(count)} người${bench ? '.' : ' khi phòng còn ấm.'}`;
      if (hasPriority && automatic) detail += ' AUTO dùng mức này.';
    } else if (canRecommend && advice === 'comfortable') {
      summary = 'Phòng đã đủ mát';
      detail = inputs ? `Mục tiêu ${target}°C · ${inputs}` : `Nhiệt độ phòng đang gần hoặc dưới mức mục tiêu ${target}°C.`;
    } else if ((hasReading || hasPriority) && roomAdviceLabels[advice]) {
      [summary, detail] = roomAdviceLabels[advice];
    }
    el('room-advice-title').closest('article').dataset.state = cool ? 'cool' : '';
    setText('room-advice-value', summary);
    setText('room-advice-detail', detail);

    const button = el('use-room-advice');
    const input = el('setpoint-input');
    const canUse = cool && (!hasPriority || !automatic) && !input.disabled && target >= Number(input.min) && target <= Number(input.max);
    button.hidden = !canUse;
    if (canUse) {
      button.value = target;
      setText('use-room-advice', `Dùng ${target}°C`);
    }
  }

  el('use-room-advice').addEventListener('click', event => {
    const input = el('setpoint-input');
    if (event.currentTarget.hidden || input.disabled) return;
    input.value = event.currentTarget.value;
    input.dispatchEvent(new Event('input'));
    input.focus();
  });

  const guide = el('room-guide');
  const guideSteps = [
    ['Khởi động và kết nối', 'Cấp nguồn cho ESP32-S3 và mở Smart Room trên cùng mạng Wi-Fi. Lần đầu, nhập IP và khóa API trong Thiết lập kết nối.', 'device-connection', 'Xem kết nối bộ điều khiển'],
    ['Chọn hoặc tạo hồ sơ', 'Chọn hồ sơ đã lưu hoặc tạo mới bằng cách học remote hay thử mã theo hãng.', 'learn-panel', 'Mở Hồ sơ điều hòa'],
    ['Xác nhận số người', 'Để A/B trống rồi xác nhận số người đang có trong phòng. Có thể ghi mốc cửa trống để kiểm tra vật cản.', 'door-count-settings', 'Mở thiết lập đếm qua cửa'],
    ['Điều khiển điều hòa', 'Hướng LED hồng ngoại về điều hòa. Thử bật máy, tắt máy, đặt nhiệt độ hoặc chỉnh quạt.', 'control-view', 'Mở Điều hòa'],
    ['Bật AUTO', 'Bấm Bật tự động để ESP32 điều khiển điều hòa. Một lệnh tay sẽ dừng AUTO.', 'automation-title', 'Mở AUTO'],
    ['Theo dõi và xem lịch sử', 'Xem nhiệt độ và độ ẩm ở Tổng quan, lượt vào ra ở Đếm người và lệnh đã phát trong Lịch sử.', 'activity-history', 'Mở Lịch sử'],
  ];
  let guideStep = 0;

  function renderGuide() {
    const baselineRequired = guideStep === 2 && latest?.occupancy_priority !== true;
    const [title, description, target, label] = baselineRequired
      ? ['Lấy nền cửa trống', 'Nếu đang thử tay, chọn Về chế độ đếm qua cửa. Để A/B trống, ghi mốc cửa rồi xác nhận số người.', 'door-count-settings', 'Mở thiết lập đếm qua cửa']
      : guideSteps[guideStep];
    setText('room-guide-progress', 'Bước ' + (guideStep + 1) + ' / ' + guideSteps.length);
    setText('room-guide-step', title);
    setText('room-guide-text', description);
    setText('room-guide-link', label);
    const link = el('room-guide-link');
    link.setAttribute('href', '#' + target);
    link.hidden = Boolean(el(target).closest('[hidden]')) ||
      (document.body.dataset.role === 'viewer' && target === 'learn-panel');
    el('room-guide-back').disabled = guideStep === 0;
    setText('room-guide-next', guideStep === guideSteps.length - 1 ? 'Xong' : 'Tiếp theo');
  }

  function openGuide() {
    if (guide.open) return;
    guideStep = 0;
    renderGuide();
    guide.showModal();
  }

  el('room-guide-open').addEventListener('click', openGuide);
  window.addEventListener('room-guide-ready', renderSetup);
  el('room-guide-back').addEventListener('click', () => {
    if (guideStep > 0) --guideStep;
    renderGuide();
  });
  el('room-guide-next').addEventListener('click', () => {
    if (guideStep === guideSteps.length - 1) return guide.close();
    ++guideStep;
    renderGuide();
  });
  el('room-guide-link').addEventListener('click', event => {
    const target = el(event.currentTarget.hash.slice(1));
    for (let panel = target.closest('details'); panel; panel = panel.parentElement.closest('details')) {
      panel.open = true;
    }
    guide.close();
  });

  let activityLoading = false, activityFetchedAt = 0, activitySnapshot = '';
  let activityTarget = '', activityTransmission = '';
  function activityRow(event) {
    const title = document.createElement('strong');
    const action = ['Bật điều hòa', 'Tắt điều hòa', 'Đặt ' + event.value + '°C', 'Tăng nhiệt độ',
      'Giảm nhiệt độ', 'Chỉnh quạt'][event.action];
    title.textContent = event.return ? 'Có người trở lại phòng' : action || 'Điều khiển';
    const when = document.createElement('span');
    when.textContent = event.epoch > 0
      ? historyDate.format(new Date(event.epoch * 1000))
      : 'Sau khởi động ' + number.format(event.uptime || 0) + ' giây';
    const header = document.createElement('div');
    header.className = 'history-row-header';
    header.append(title, when);
    const detail = document.createElement('p');
    const origin = event.hand_test && event.auto ? 'AUTO thử' : event.auto ? 'AUTO' : 'Tay';
    const result = event.return ? 'Vắng ' + number.format(event.seconds || 0) + ' giây'
      : event.sent ? 'ESP32 đã phát IR' : 'Chưa phát IR';
    const badge = document.createElement('span');
    badge.className = 'history-origin';
    badge.dataset.automatic = String(event.auto);
    badge.textContent = origin;
    detail.append(badge, result + (event.people >= 0 ? ' · ' + event.people + ' người' : ''));
    const item = document.createElement('li');
    item.append(header, detail);
    return item;
  }

  async function refreshActivity(data) {
    const target = data.config?.mode === 'hardware' ? data.config.device_url || '' : '';
    const list = el('activity-list');
    if (target !== activityTarget) {
      activityTarget = target;
      activityFetchedAt = 0;
      activitySnapshot = '';
      activityTransmission = '';
      list.replaceChildren();
      list.hidden = true;
      setText('activity-status', 'Đang đọc lịch sử ESP32…');
    }
    if (data.config?.mode !== 'hardware') {
      setText('activity-status', 'Phiên mô phỏng hiển thị các mốc tự động bên dưới.');
      return;
    }
    if (!data.online) {
      setText('activity-status', 'Chờ kết nối ESP32 để cập nhật lịch sử.');
      return;
    }
    const transmission = `${data.boot_id}:${data.tx?.sequence || 0}:${data.event?.sequence || 0}`;
    if (activityLoading || (transmission === activityTransmission && Date.now() - activityFetchedAt < 8000)) return;
    activityLoading = true;
    activityFetchedAt = Date.now();
    activityTransmission = transmission;
    try {
      const history = await api('/api/activity');
      if (activityTarget !== target) return;
      const events = history.ready && Array.isArray(history.events) ? history.events : [];
      const snapshot = JSON.stringify(events);
      if (snapshot !== activitySnapshot) {
        list.replaceChildren(...events.map(activityRow));
        activitySnapshot = snapshot;
      }
      list.hidden = !events.length;
      setText('activity-status', events.length ? 'Lệnh tay và AUTO lưu trên ESP32.' :
        history.ready ? 'ESP32 chưa ghi nhận lệnh điều hòa.' : 'Thiết bị chưa có lịch sử điều khiển.');
    } catch (error) {
      if (activityTarget === target) setText('activity-status', error.message);
    } finally {
      activityLoading = false;
    }
  }

  function historyRow(event) {
    const row = document.createElement('li');
    const preview = event.source === 'simulation';
    row.dataset.kind = event.kind;
    const header = document.createElement('div');
    header.className = 'history-row-header';
    const title = document.createElement('strong');
    title.textContent = {
      occupancy: 'Cập nhật số người', waiting: 'Tạm chờ', manual: 'Dừng tự động',
      policy: 'Cài đặt tự động', adjustment: preview ? 'Cập nhật điều hòa' : event.result === 'simulated' ? 'Lệnh mô phỏng' : 'Đã gửi lệnh',
      error: event.command ? 'Chưa xác nhận lệnh' : 'Tự động đã dừng',
    }[event.kind] || 'Trạng thái';
    const when = document.createElement('time');
    when.dateTime = event.time;
    when.textContent = historyDate.format(new Date(event.time));
    header.append(title, when);
    const details = [event.source === 'esp32' ? 'ESP32' : preview ? 'Trên web' : event.mode === 'simulation' ? 'Mô phỏng' : 'Thiết bị thật'];
    if (Number.isInteger(event.count)) details.push(`${event.count} người`);
    if (Number.isInteger(event.observed_count)) details.push(`${event.observed_count} người lúc web đọc`);
    if (event.command === 'power_off') {
      details.push('Yêu cầu tắt');
    } else if (Number.isFinite(event.temperature)) {
      const before = Number.isFinite(event.previous_temperature) ? `${event.previous_temperature}°C → ` : '';
      details.push(`${before}${event.temperature}°C`);
    }
    if (event.result === 'ir_sent') details.push('ESP32 đã phát IR');
    const detail = document.createElement('p');
    detail.className = 'history-row-detail';
    detail.textContent = details.join(' · ');
    const reason = document.createElement('p');
    reason.textContent = event.message;
    row.append(header, detail, reason);
    return row;
  }

  async function refreshHistory(data) {
    const status = el('automation-history-status');
    el('automation-history').hidden = false;
    el('automation-history-note').hidden = data.source !== 'esp32';
    if (!Number.isInteger(data.history_revision)) {
      status.textContent = 'Chạy lại CHAY_CHATBOT.cmd để tải lịch sử tự động.';
      return;
    }
    const key = `${data.session}:${data.history_revision}`;
    if (historyLoading || (key === historyKey && Date.now() - historyFetchedAt < 15000)) return;
    historyLoading = true;
    historyKey = key;
    historyFetchedAt = Date.now();
    try {
      const {events} = await api('/api/automation/history');
      const list = el('automation-history-list');
      const first = events[0]?.id || '';
      if (first !== newestEvent) {
        list.replaceChildren(...events.map(historyRow));
        newestEvent = first;
      }
      list.hidden = !events.length;
      el('automation-history-csv').hidden = !events.length;
      const hint = data.history_warning || (events.length ? `${events.length} mốc gần nhất · giờ Việt Nam` : 'Chưa có mốc tự động nào được lưu.');
      if (status.textContent !== hint) status.textContent = hint;
    } catch (error) {
      status.textContent = error.message;
    } finally {
      historyLoading = false;
    }
  }

  function renderLink(state) {
    const connected = Boolean(state?.connected ?? state?.usb_connected);
    const demo = state?.simulated === true;
    const stats = state?.link_metrics || {};
    const format = (value, suffix = '') => Number.isFinite(value) ? number.format(value) + suffix : '—';
    const age = stats.frame_age_ms;
    setText('monitor-title', demo ? 'Giám sát dữ liệu' : 'Giám sát kết nối');
    setText('monitor-link', !state ? 'Chờ dữ liệu' : demo ? (connected ? 'Đang nhận dữ liệu' : 'Đã tạm ngắt') :
      (connected ? 'Đã kết nối' : 'Mất kết nối'));
    setText('monitor-errors-label', demo ? 'Lỗi luồng dữ liệu' : 'Lỗi truy vấn Wi-Fi');
    el('monitor-link').className = `room-status ${connected ? 'good' : 'warn'}`;
    setText('monitor-frames', format(state?.received_frames));
    setText('monitor-errors', demo || state?.transport === 'wifi' ? format(stats.polls_failed) : '—');
    setText('monitor-rtt', format(stats.last_poll_ms, ' ms'));
    setText('monitor-age', age >= 1000 ? format(age / 1000, ' giây') : format(age, ' ms'));
  }

  function renderPeopleReadiness(state) {
    const edge = state?.edge || {};
    const sensor = state?.sensor || {};
    const sr05 = sensor.model === 'sr05';
    let hint;
    if (!state) {
      hint = 'Đang chờ trạng thái bộ đếm.';
    } else if (!state.connected && !state.usb_connected) {
      hint = state.simulated ? 'Luồng dữ liệu đang tạm ngắt.' :
        latest?.reachable === false ? '' : 'Bộ đếm đang mất kết nối.';
    } else if (sensor.ready === false) {
      if (['sensor_not_found', 'sensor_not_found_check_SDA8_SCL9'].includes(sensor.message)) {
        hint = 'Chưa tìm thấy VL53L8CX. Kiểm tra nguồn, GND chung, SDA GPIO8 và SCL GPIO9 trong mục Đếm người.';
      } else if (['starting_sensor', 'loading_sensor_firmware', 'waiting_for_first_frame'].includes(sensor.message)) {
        hint = 'Cảm biến đang khởi tạo. Chờ dữ liệu sẵn sàng trong mục Đếm người.';
      } else if (sensor.message === 'paused_for_IR_learning') {
        hint = 'Cảm biến đang tạm dừng khi học remote. Hoàn tất học để tiếp tục đo.';
      } else {
        hint = 'Cảm biến chưa sẵn sàng. Vào Đếm người để kiểm tra nguồn, dây nối và thông báo lỗi.';
      }
    } else if (!edge.frame || ['stale', 'disconnected'].includes(edge.quality)) {
      hint = 'Đang chờ số đo mới từ bộ đếm.';
    } else if (sensor.message === 'check_sr05_echo') {
      hint = 'Cần số đo hợp lệ từ cả A và B.';
    } else if (edge.quality === 'calibrating') {
      hint = 'Đang lấy nền. Giữ cửa trống.';
    } else if (edge.hand_test === true) {
      hint = edge.room_valid ? `Bộ đếm đang nhận ${edge.room_count} người.` : 'Để cả hai vùng trống để khởi tạo số đếm.';
    } else if (!edge.baseline_optional && (edge.quality === 'uncalibrated' || !(edge.background_zones >= (sr05 ? 2 : 40)))) {
      hint = 'Lấy nền cửa trống trong tab Đếm người.';
    } else if (edge.quality !== 'good') {
      hint = 'Phép đo chưa ổn định. Kiểm tra chất lượng dữ liệu trong Đếm người trước khi dùng bộ đếm phòng.';
    } else if (edge.config?.mode !== 'doorway') {
      hint = 'Cần bộ đếm qua cửa. Trong Đếm người, dùng Căn chiều đi vào rồi xác nhận số ban đầu.';
    } else if (edge.baseline_optional && edge.doorway_pending) {
      hint = 'Đang chốt lượt A/B. AUTO sẽ dùng số người sau khi cửa trống.';
    } else if (state.occupancy?.reason === 'conflict') {
      hint = edge.baseline_optional && edge.room_valid
        ? 'A/B đang đếm 0 và radar thấy người. Chờ lượt A → B hoặc xác nhận lại số người.'
        : state.occupancy.message;
    } else if (!edge.room_valid || !Number.isInteger(edge.room_count) || edge.room_count < 0) {
      hint = 'Xác nhận số người thực tế trong tab Đếm người.';
    } else if (latest?.source === 'esp32') {
      hint = edge.baseline_optional && edge.room_count > 0
        ? `Đang dùng số đếm A/B (${edge.room_count} người).`
        : `Bộ đếm đang nhận ${edge.room_count} người.`;
    } else {
      hint = state.occupancy?.message || 'Đang chờ bộ đếm qua cửa và radar xác nhận.';
    }
    const mode = sr05 && typeof edge.hand_test === 'boolean'
      ? edge.hand_test ? 'Thử tay A/B' : 'Đếm qua cửa' : '';
    setText('automation-sensor-status', mode && hint ? `${mode} · ${hint}` : hint);
  }

  function benchGateReady(state) {
    const edge = state?.edge;
    return Boolean(state?.connected && state.sensor?.ready !== false && edge?.quality === 'good' &&
      edge.room_valid && edge.gate_clear && !edge.doorway_pending);
  }

  function updateControlMode() {
    const reachable = Boolean(latest && latest.reachable !== false);
    const canConfigure = Boolean(token) && reachable && account?.role !== 'viewer';
    const edge = latestPeople?.edge;
    const handTest = edge?.hand_test === true;
    const confirmed = latestPeople?.connected && edge?.room_valid && Number.isInteger(edge.room_count);
    const waitingForSetup = !latest?.enabled && (latest?.occupancy_priority
      ? handTest ? !benchGateReady(latestPeople) : !confirmed
      : handTest && (!benchGateReady(latestPeople) || current?.state?.power !== true));
    const manual = el('automation-manual');
    const auto = el('automation-toggle');
    manual.setAttribute('aria-pressed', String(reachable && latest.enabled === false));
    auto.setAttribute('aria-pressed', String(reachable && latest.enabled === true));
    manual.disabled = saving || !canConfigure;
    auto.disabled = saving || !canConfigure || Boolean(waitingForSetup);
    el('control-mode-setup').hidden = !canConfigure || !waitingForSetup;
    setText('control-mode-setup', handTest ? 'Kiểm tra A/B để bật AUTO' : 'Xác nhận số người để bật AUTO');
  }

  function peopleGroup(count, policy) {
    return count <= policy.small_max ? 'small' : count <= policy.medium_max ? 'medium' : 'large';
  }

  function temperatureForPeople(count, policy) {
    return policy ? policy[`${peopleGroup(count, policy)}_temp`] : null;
  }

  function renderAdaptiveRules() {
    const section = el('automation-adjustments');
    section.hidden = latest?.source !== 'esp32' || latest.adaptive_cooling !== true;
    if (section.hidden) return;
    if (latest.occupancy_priority) renderOccupancyTable();

    const profile = current?.capabilities;
    const usesLearnedTemperatures = profile?.backend === 'raw';
    const priority = latest.occupancy_priority === true;
    el('auto-crowd-preview').hidden = priority && !usesLearnedTemperatures;
    el('auto-heat-rules').hidden = usesLearnedTemperatures;
    if (usesLearnedTemperatures) {
      setText('auto-crowd-preview', 'Hồ sơ phát lại dùng các mức nhiệt cơ sở đã học.');
      return;
    }

    const minimum = profile?.temp_min ?? 17;
    const maximum = profile?.temp_max ?? 30;
    setText('auto-adaptive-floor', `Giới hạn khi hạ thêm là ${Math.max(23, minimum)}°C với hồ sơ đang chọn.`);

    const small = el('auto-small-max');
    const medium = el('auto-medium-max');
    const large = el('auto-large-temp');
    if (!small.validity.valid || !medium.validity.valid || !large.validity.valid ||
        small.valueAsNumber >= medium.valueAsNumber) {
      setText('auto-crowd-preview', 'Nhập ngưỡng nhóm và mức cơ sở hợp lệ để xem trước.');
      return;
    }

    // Match OccupancyControl::coolingTarget before the room temperature adjustment.
    const first = medium.valueAsNumber + 1;
    const base = large.valueAsNumber;
    const floor = Math.max(minimum, Math.min(23, base));
    const maxPeople = 200;
    const bands = [[first, first, 0], [first + 1, Math.min(first + 3, maxPeople), 1], [first + 4, maxPeople, 2]];
    const preview = bands.filter(([start]) => start <= maxPeople).map(([start, end, drop]) => {
      const people = start === end ? String(start) : end === maxPeople ? `từ ${start}` : `${start}–${end}`;
      const temperature = Math.min(maximum, Math.max(floor, base - drop));
      return `${people} người → ${temperature}°C`;
    });
    setText('auto-crowd-preview', `Nhóm đông trước khi tính nhiệt độ phòng · ${preview.join(' · ')}`);
  }

  let occupancyTableKey;
  function renderOccupancyTable() {
    const form = el('automation-form');
    const policy = {...latest.policy};
    if (dirty) {
      for (const input of form.elements) {
        if (input.name && input.validity.valid) {
          policy[input.name] = input.type === 'checkbox' ? input.checked : input.valueAsNumber;
        }
      }
    }
    const profile = current?.capabilities;
    const minimum = profile?.temp_min ?? 17;
    const maximum = profile?.temp_max ?? 30;
    const raw = profile?.backend === 'raw';
    const handTest = latestPeople?.edge?.hand_test === true;
    const edge = latestPeople?.edge;
    const count = latestPeople?.connected && edge?.room_valid ? edge.room_count : latest.room_count;
    const invalid = dirty && (!form.checkValidity() || policy.small_max >= policy.medium_max);
    const key = JSON.stringify([policy, minimum, maximum, raw, handTest, count, dirty, invalid]);
    if (key === occupancyTableKey) return;
    occupancyTableKey = key;
    const rows = el('auto-table-rows');
    rows.replaceChildren();
    setText('auto-table-caption', invalid ? 'Kiểm tra lại các ngưỡng và giá trị vừa nhập' :
      dirty ? 'Xem trước quy tắc chưa lưu' : 'Mức làm mát theo số người');
    if (invalid) return;

    const {small_max, medium_max, small_temp, medium_temp, large_temp} = policy;
    const firstLarge = medium_max + 1;
    const bands = [[1, small_max, small_temp, 0], [small_max + 1, medium_max, medium_temp, 0]];
    if (raw) bands.push([firstLarge, 200, large_temp, 0]);
    else bands.push([firstLarge, firstLarge, large_temp, 0],
      [firstLarge + 1, Math.min(firstLarge + 3, 200), large_temp, 1],
      [firstLarge + 4, 200, large_temp, 2]);

    const appendRow = (label, normal, hot, active) => {
      const row = rows.insertRow();
      if (active) row.setAttribute('aria-current', 'true');
      const heading = document.createElement('th');
      heading.scope = 'row';
      heading.textContent = label;
      row.append(heading);
      row.insertCell().textContent = normal;
      row.insertCell().textContent = hot;
    };
    const empty = policy.empty_off ? `Tắt sau ${handTest ? 2 : policy.empty_seconds} giây` : 'Giữ nguyên';
    appendRow('0 người', empty, '—', count === 0);
    for (const [start, end, base, drop] of bands) {
      if (start > end) continue;
      const label = start === end ? `${start}` : end === 200 ? `Từ ${start}` : `${start}–${end}`;
      const floor = Math.max(minimum, Math.min(23, base));
      const normal = raw ? base : Math.min(maximum, Math.max(floor, base - drop));
      const hot = raw ? base : Math.min(maximum, Math.max(floor, base - drop - 1));
      appendRow(`${label} người`, `${normal}°C`, `${hot}°C`,
        Number.isInteger(count) && count >= start && count <= end);
    }
  }

  function renderPolicyTiming() {
    const handTest = latestPeople?.edge?.hand_test === true;
    const temperatureCooldown = latest?.temperature_cooldown_seconds;
    const handoff = latest?.manual_handoff_cooldown_seconds;
    el('auto-trial-timing').hidden = latest?.source !== 'esp32' || (!handTest && !temperatureCooldown);
    if (!handTest && temperatureCooldown) {
      const handoffText = handoff ? ` Khi chuyển từ tay sang AUTO, lần bật đầu chờ tối thiểu ${handoff} giây từ lệnh IR trước và chờ số người ổn định.` : '';
      setText('auto-trial-timing', `Khi máy đang chạy, hai lệnh đổi nhiệt cách nhau ít nhất ${temperatureCooldown} giây.${handoffText}`);
    } else if (latest?.occupancy_priority) {
      setText('auto-trial-timing', 'Thử tay dùng 2 giây xác nhận và cách 5 giây giữa hai lệnh. AUTO dùng số đếm A/B để bật, chỉnh nhiệt hoặc tắt theo quy tắc phòng trống.');
    } else {
      setText('auto-trial-timing', 'Chế độ thử tay dùng 2 giây để ổn định, cách 5 giây giữa hai lệnh và chỉ đổi nhiệt độ. Thời gian trong bảng áp dụng khi đếm qua cửa.');
    }
  }

  function renderSetup() {
    const data = current;
    const panel = el('setup-flow');
    panel.hidden = data?.config?.demo === true || account?.role === 'viewer';
    if (panel.hidden) return;

    const people = latestPeople;
    const edge = people?.edge;
    const bench = edge?.hand_test === true;
    const priority = latest?.occupancy_priority === true;
    const ready = people?.connected || people?.usb_connected;
    const count = edge?.room_count;

    let title, detail, action;
    if (!data?.online || data.config?.mode !== 'hardware') {
      title = 'Kết nối ESP32';
      detail = 'Chọn bộ điều khiển để đọc A/B và dùng hồ sơ điều hòa.';
      action = () => el('open-settings').click();
    } else if (!ready) {
      title = 'Chờ bộ đếm';
      detail = 'Đã kết nối bộ điều khiển. Đang chờ nhận số đo từ A và B.';
    } else if (data.configuring || !data.state?.profile) {
      title = 'Mở hồ sơ điều hòa';
      detail = 'Chọn hồ sơ điều hòa đã học hoặc hoàn tất các bước học remote.';
      action = () => { el('learn-panel').open = true; el('learn-panel').scrollIntoView(); };
    } else if (edge?.quality === 'calibrating') {
      title = 'Đang lấy nền';
      detail = 'Giữ hai vùng A và B trống cho đến khi lấy nền xong.';
    } else if (people?.sensor?.ready === false || !edge?.frame ||
        ['low_quality', 'stale', 'disconnected'].includes(edge.quality)) {
      title = 'Chờ số đo A/B';
      detail = 'Để hai mắt trống và chờ cả A và B có số đo hợp lệ.';
    } else if (!bench && !edge?.baseline_optional && !edge?.background_zones) {
      title = 'Mở lấy nền';
      detail = 'Để cửa trống, sau đó lấy nền A/B để ESP32 có mốc khoảng cách.';
      action = () => el('doorway-open-setup').click();
    } else if (!edge?.room_valid || !Number.isInteger(count) ||
        (!priority && people.occupancy?.reason === 'conflict')) {
      title = 'Xác nhận số người';
      detail = bench ? 'Để cả hai vùng trống rồi nhập số người ban đầu.' :
        'Nhập số người đang có trong phòng khi vùng cửa trống.';
      action = () => el('doorway-open-setup').click();
    } else if (bench && !priority && data.state?.power !== true) {
      const recommendation = data.room_conditions;
      const target = recommendation?.people === count && Number.isInteger(recommendation.target_c)
        ? recommendation.target_c : temperatureForPeople(count, latest?.policy);
      title = 'Mở đặt nhiệt độ';
      detail = Number.isInteger(target) && count > 0 ? `Đặt ${target}°C cho ${count} người rồi bấm Áp dụng.` :
        'Đặt nhiệt độ ban đầu và bấm Áp dụng để bật máy trước khi bật AUTO.';
      action = () => {
        const input = el('setpoint-input');
        if (Number.isInteger(target) && target >= Number(input.min) && target <= Number(input.max)) {
          input.value = target;
          input.dispatchEvent(new Event('input'));
        }
        input.focus();
      };
    } else if (bench && !benchGateReady(people)) {
      title = 'Chờ hai mắt trống';
      detail = 'Để cả hai vùng trống để chốt lượt. Bộ đếm cần một cặp số đo hợp lệ.';
    } else if (!latest?.enabled) {
      title = 'Bật tự động';
      detail = priority && !bench && (!edge.gate_clear || edge.doorway_pending)
        ? 'Có thể bật AUTO ngay. ESP32 sẽ chờ chốt lượt qua cửa trước khi điều khiển máy.'
        : `Đã xác nhận ${count} người. Bật AUTO để ESP32 áp dụng quy tắc điều hòa.`;
      if (!el('automation-toggle').disabled) action = () => el('automation-toggle').click();
    } else if (priority && !bench && people.occupancy?.reason === 'conflict') {
      title = 'AUTO đang chờ số người';
      detail = 'Radar thấy người khi A/B báo 0. Nếu đã có người trong phòng, xác nhận lại số người.';
      action = () => el('doorway-open-setup').click();
    } else {
      title = 'Xem lượt qua cửa';
      detail = 'AUTO đang bật. Theo dõi lượt qua cửa và lệnh IR trong lịch sử.';
      action = () => el('doorway-history-title').scrollIntoView();
    }
    setText('setup-next', title);
    setText('setup-next-detail', detail);
    el('setup-next').disabled = !token || !action;
    el('setup-next').onclick = action || null;
  }

  function renderRoom(data) {
    if (!data) {
      latest = null;
      setText('automation-reason', 'Chưa đọc được trạng thái AUTO.');
      setText('automation-badge', 'Chưa sẵn sàng');
      updateControlMode();
      el('automation-adaptive-note').hidden = true;
      el('automation-adjustments').hidden = true;
      el('auto-occupancy-rules').hidden = true;
      document.querySelector('.automation-bands').hidden = false;
      el('auto-trial-timing').hidden = true;
      document.querySelector('.automation-bands [aria-current="true"]')?.removeAttribute('aria-current');
      return;
    }
    const hadStatus = latest !== null;
    latest = data;
    refreshHistory(data);
    renderPeopleReadiness(latestPeople);
    const board = data.source === 'esp32';
    const demo = data.source === 'simulation';
    const adaptive = board && data.adaptive_cooling === true;
    const priority = adaptive && data.occupancy_priority === true;
    el('auto-occupancy-rules').hidden = !priority;
    document.querySelector('.automation-bands').hidden = priority;
    setText('automation-title-label', adaptive ? 'Tự động theo số người và nhiệt độ' : 'Tự động theo số người');
    const adaptiveNote = el('automation-adaptive-note');
    adaptiveNote.hidden = !adaptive;
    if (adaptive) {
      const target = data.target_temperature;
      const baseNote = priority ? 'Cột phòng nóng áp dụng khi nhiệt độ cao hơn mức theo số người từ 3°C.' :
        'Bảng dưới là mức cơ sở. ESP32 có thể hạ thêm khi phòng nóng hoặc đông người.';
      const waiting = data.enabled && Number.isInteger(data.wait_seconds) && data.wait_seconds > 0;
      setText('automation-adaptive-note', Number.isInteger(target) && target > 0
        ? priority ? `Mục tiêu AUTO ${target}°C${waiting ? ' · Đang chờ phát IR' : ''}.`
          : `AUTO đang tính ${target}°C. ${baseNote}` : baseNote);
    }
    setText('automation-source', board
      ? 'Chọn chế độ trong thẻ Điều hòa. Khi bạn gửi lệnh tay, ESP32 chuyển về Điều khiển tay.'
      : demo ? 'Thời gian chờ AUTO được rút ngắn trong bản xem trước.' :
        data.reachable === false ? '' : 'AUTO chạy trên máy tính và dừng khi tắt web.');
    for (const input of el('automation-form').querySelectorAll('input[name$="_temp"]')) input.min = board || demo ? 17 : 16;
    el('auto-stable').min = demo ? 1 : data.temperature_cooldown_seconds ? 5 : 15;
    setText('auto-cooldown-label', data.manual_handoff_cooldown_seconds ? 'Chờ giữa các lệnh AUTO bật/tắt' :
      data.temperature_cooldown_seconds ? 'Chờ trước lệnh bật/tắt' : 'Giữa hai lệnh');
    el('auto-cooldown').min = demo ? 1 : 120;
    el('auto-empty').min = demo ? 1 : 180;
    setText('automation-badge', data.reachable === false ? 'Mất kết nối' :
      priority ? data.enabled ? 'AUTO đang điều khiển' : 'Điều khiển tay' : data.enabled ? 'Đang bật' : 'Đang tắt');
    el('automation-badge').className = `room-status ${data.reachable === false ? 'warn' : data.enabled ? 'good' : ''}`;
    setText('automation-reason', data.reachable === false ? 'Kết nối lại ESP32 để xem trạng thái AUTO.' : data.reason);
    const canConfigure = Boolean(token) && data.reachable !== false && account?.role !== 'viewer';
    updateControlMode();
    el('automation-save').disabled = saving || !canConfigure;
    const policy = data.policy;
    const count = data.room_count;
    const activeGroup = data.enabled && data.reachable !== false && Number.isInteger(count) && count > 0
      ? peopleGroup(count, policy)
      : null;
    setText('auto-band-small', policy.small_max === 1 ? '1 người' : `1–${policy.small_max} người`);
    setText('auto-band-medium', policy.small_max + 1 === policy.medium_max ?
      `${policy.medium_max} người` : `${policy.small_max + 1}–${policy.medium_max} người`);
    setText('auto-band-large', `Từ ${policy.medium_max + 1} người`);
    for (const group of ['small', 'medium', 'large']) {
      setText(`auto-temp-${group}`, `${policy[`${group}_temp`]}°C`);
      el(`auto-band-${group}`).parentElement.setAttribute('aria-current', String(group === activeGroup));
    }
    if (!dirty) {
      for (const [key, value] of Object.entries(data.policy)) {
        const input = el('automation-form').elements.namedItem(key);
        if (input?.type === 'checkbox') input.checked = value;
        else if (input) input.value = value;
      }
    }
    renderAdaptiveRules();
    renderPolicyTiming();
    for (const event of data.events || []) {
      if (seenEvents.has(event.id)) continue;
      seenEvents.add(event.id);
      if (hadStatus && (event.kind === 'adjustment' || (event.kind === 'error' && event.command))) {
        notifyAuto(event.command === 'power_off', event.temperature, event.message, event.kind === 'error');
      }
    }
    renderSetup();
  }

  async function saveRoom(body) {
    if (saving || !latest || !token) return;
    const message = el(body.policy ? 'automation-message' : 'control-mode-message');
    message.textContent = '';
    saving = true;
    renderRoom(latest);
    try {
      const result = await api('/api/automation', body);
      if (body.policy) {
        dirty = false;
        el('control-mode-message').textContent = '';
      }
      renderRoom(result);
      if (current && (result.occupancy_priority || current.room_conditions?.advice === 'hand_test')) renderConditions(current);
      if (body.policy) message.textContent = 'Đã lưu quy tắc.';
    } catch (error) {
      message.textContent = previewText(error.message);
    } finally {
      saving = false;
      if (latest) renderRoom(latest);
    }
  }

  el('automation-manual').addEventListener('click', () => {
    if (latest?.enabled === true) saveRoom({enabled: false});
  });
  el('control-mode-setup').addEventListener('click', event => {
    const setup = el('doorway-open-setup');
    if (!setup.hidden) {
      event.preventDefault();
      setup.click();
    }
  });
  el('automation-toggle').addEventListener('click', () => {
    if (!latest || latest.enabled) return;
    if (dirty) {
      el('control-mode-message').textContent = 'Lưu quy tắc AUTO đang chỉnh trước khi bật.';
      return;
    }
    saveRoom({enabled: true});
  });
  el('automation-form').addEventListener('input', () => {
    dirty = true;
    renderAdaptiveRules();
  });
  el('automation-form').addEventListener('submit', event => {
    event.preventDefault();
    const policy = {};
    for (const input of el('automation-form').elements) {
      if (!input.name) continue;
      policy[input.name] = input.type === 'checkbox' ? input.checked : Number(input.value);
    }
    saveRoom({policy});
  });
  function notifyAuto(off, temperature, detail, error = false, starting = false) {
    const action = off ? 'Tắt điều hòa' : Number.isFinite(temperature) ?
      (starting ? 'Bật điều hòa ở ' : 'Đặt ') + number.format(temperature) + ' °C' : 'Điều chỉnh điều hòa';
    showNotice('AUTO · ' + action, detail, error);
  }

  function notifyPassages(state) {
    const edge = state?.edge;
    if (!state?.connected || !edge?.frame || edge.quality === 'stale') return;
    const source = `${state.device_url || state.port || ''}:${edge.frame.boot_id || state.sensor?.boot_id || ''}`;
    const events = Array.isArray(edge.events) ? edge.events.filter(event => ['in', 'out'].includes(event.kind)) : [];
    const key = event => `${event.id ?? event.time}:${event.track_id ?? ''}:${event.kind}`;
    if (passageFeed?.source === source) {
      for (const event of events) {
        const age = Number.isFinite(event.time) ? Date.now() / 1000 - event.time : 0;
        if (passageFeed.keys.has(key(event)) || age > 8) continue;
        const detail = Number.isInteger(event.count) ? `Trong phòng: ${event.count} người` : 'Số người đang chờ xác nhận.';
        showNotice(event.kind === 'in' ? 'Có người vào · +1' : 'Có người ra · −1', detail, false, '#doorway-history-title');
      }
    }
    passageFeed = {source, keys: new Set(events.map(key))};
  }

  window.addEventListener('room-ac-status', event => {
    const data = event.detail;
    renderRoom(data.automation);
    renderConditions(data);
    refreshActivity(data);
    if (!data.online || data.automation?.source !== 'esp32' || !data.boot_id) return;
    const device = data.config.device_url;
    const sequence = data.tx?.sequence || 0;
    if (lastBoardTx?.device === device && lastBoardTx.boot === data.boot_id &&
        sequence !== lastBoardTx.sequence && data.event?.code === 'DOOR_AUTO_IR_SENT' && data.tx?.completed === true) {
      notifyAuto(data.tx.power === false, data.state?.temperature, 'ESP32 đã phát hồng ngoại.', false, lastBoardTx.power !== true);
    }
    if (lastBoardTx?.device === device && lastBoardTx.boot === data.boot_id && lastBoardTx.enabled &&
        !data.automation.enabled && data.automation.reason?.includes('chưa phát được lệnh IR')) {
      showNotice('AUTO · Lệnh chưa hoàn tất', data.automation.reason, true);
    }
    lastBoardTx = {device, boot: data.boot_id, sequence, power: data.state?.power, enabled: data.automation.enabled};
  });
  window.addEventListener('room-people-status', event => {
    latestPeople = event.detail;
    renderPolicyTiming();
    if (latest?.occupancy_priority && !el('auto-occupancy-rules').hidden) renderOccupancyTable();
    if (current?.room_conditions?.advice === 'hand_test') renderConditions(current);
    notifyPassages(latestPeople);
    renderPeopleReadiness(latestPeople);
    updateControlMode();
    renderSetup();
    renderLink(latestPeople);
  });
  if (typeof current !== 'undefined' && current) renderRoom(current.automation);
})();
