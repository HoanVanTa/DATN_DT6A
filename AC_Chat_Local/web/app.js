'use strict';
const $ = id => document.getElementById(id);
const multi = 'smartir-multi-ac-chat-1';
let token = '', current, busy = false, timer, profileRows = [], profileKey = '', loadedDevice = '', lastPanel = '';
let remotePress = null;
let captureRetry = null;
let deleteTarget = null;
let account = null;
let setpointEdited = false, fanEdited = false;
let catalogEntries = [], catalogLoaded = false, catalogFailed = false;
const learningSteps = ['on', 'temp_up_1', 'temp_up_2', 'temp_down_1', 'temp_down_2',
  'fan_low', 'fan_medium', 'fan_high', 'fan_auto', 'off'];
const temperatureBeforeOffsets = {temp_up_1: 0, temp_up_2: 1, temp_down_1: 2, temp_down_2: 1};
const fanSteps = ['fan_low', 'fan_medium', 'fan_high', 'fan_auto'];
const fanLevels = ['AUTO', 'THẤP', 'VỪA', 'CAO'];
const staleSetupMessage = 'Bước thiết lập đã thay đổi. Đọc hướng dẫn mới rồi thử lại.';

async function api(path, body) {
  const options = {cache: 'no-store'};
  if (body) Object.assign(options, {method: 'POST', headers: {
    'Content-Type': 'application/json', 'X-Chat-Token': token
  }, body: JSON.stringify(body)});
  const response = await fetch(path, options);
  if (response.status === 401) window.location.replace('/login');
  const data = await response.json();
  if (!response.ok) throw new Error(data.message || `HTTP ${response.status}`);
  return data;
}

function previewText(text, data = current) {
  return data?.virtual_remote ? text?.replace(/(remote) ảo/gi, '$1') : text;
}

const phaseButtons = {
  fan_choice: [['learn_fans', 'Có, học thêm quạt'], ['learn_skip', 'Không, bỏ qua']],
  learn_save: [['learn_save', 'Thử lưu hồ sơ lại']],
  discover_save: [['discover_save', 'Thử lưu hồ sơ lại']],
  discover_ready: [['discover_ready', 'Máy đang tắt']],
  discover_try: [['discover_try', 'Phát thử ON']],
  discover_feedback: [['discover_yes', 'Máy đã bật'], ['discover_no', 'Máy chưa bật'], ['discover_retry', 'Thử lại mẫu này']]
};

function setupInProgress(data) {
  return Boolean(data?.configuring || remotePress);
}

const prompts = {
  fan_choice: 'Đã thu chuỗi tăng và giảm nhiệt độ. Bạn có muốn học thêm các mức quạt?',
  discover_ready: 'Cấp điện, để điều hòa ở trạng thái tắt và hướng LED phát vào mắt nhận.',
  discover_feedback: 'Đã gửi lệnh ON. Quan sát điều hòa rồi chọn kết quả bên dưới.'
};

function learningStartTemperature(data) {
  const value = data.learning_start_temperature;
  return Number.isInteger(value) && value >= 17 && value <= 28 ? value : 26;
}

function guideText(data) {
  const event = data.event || {};
  if (data.guidance?.text) return previewText(data.guidance.text, data);
  if (prompts[data.phase]) return prompts[data.phase];
  if (data.phase === 'discover_try' && event.code === 'DISCOVERY_CANDIDATE') {
    return event.message.replace(/Gõ discover try.*$/, 'Bấm “Phát thử ON” khi sẵn sàng.');
  }
  return event.message || '';
}

function captureStep(data) {
  return ['learn_raw', 'learn_retry', 'learn_reposition'].includes(data.phase) ? data.event?.step : data.phase;
}

function captureInstruction(data, step) {
  if (data.virtual_remote) return ['Thử học remote', 'Chọn “Mô phỏng bấm nút remote” để tạo mẫu.'];
  if (step === 'on') return ['Thu lệnh BẬT', 'Hướng remote vào mắt thu, bấm COOL hoặc ON/POWER một lần.'];
  if (step === 'off') return ['Thu lệnh TẮT', 'Hướng remote vào mắt thu, bấm OFF hoặc POWER một lần.'];
  const start = data.learning_start_temperature ?? 25;
  if (Object.hasOwn(temperatureBeforeOffsets, step)) {
    const before = data.guidance?.temperature_step?.before ?? start + temperatureBeforeOffsets[step];
    const up = step.startsWith('temp_up');
    const target = before + (up ? 1 : -1);
    return ['Thu mẫu nhiệt độ', `Từ ${before}°C, bấm ${up ? 'tăng một lần lên' : 'giảm một lần xuống'} ${target}°C. Giữ COOL và mức quạt ban đầu.`];
  }
  const fan = fanLevels[(fanSteps.indexOf(step) + 1) % fanLevels.length];
  return ['Thu mẫu quạt', `Bấm FAN đến mức ${fan}. Giữ COOL và ${start}°C.`];
}

function learningView(data) {
  const step = captureStep(data);
  const result = remotePress?.result;
  const matchesStep = step === remotePress?.context.phase;
  const timedOut = data.phase === 'learn_retry' && (!remotePress || matchesStep);
  if (result === 'received') {
    return {kind: 'received', title: 'Đã thu đúng mẫu', actions: [
      ['next_capture', data.phase === 'idle' ? 'Hoàn tất' : 'Sang bước tiếp theo']]};
  }
  if (captureRetry || data.phase === 'learn_reposition') {
    return {kind: 'reposition', title: 'Chuẩn bị remote để thu lại', text: retryPreparationText(data, step),
      actions: [['resume_capture_retry', 'Bắt đầu thu lại']]};
  }
  if (matchesStep && result === 'raw_pending' && data.phase === 'learn_raw') {
    const power = step === 'off' ? 'TẮT' : 'BẬT';
    const temp = data.event?.expected_temperature ?? data.learning_start_temperature ?? 25;
    const fan = fanLevels[data.learning_expected_fan];
    const settings = [power, 'COOL', `${temp}°C`, fan && `quạt ${fan}`].filter(Boolean).join(', ');
    return {kind: 'raw', title: 'Đã thu mẫu RAW', text: `Chỉ xác nhận nếu remote đang ở đúng trạng thái ${settings}.`,
      actions: [['learn_accept', 'Xác nhận mẫu RAW'], ['prepare_capture_retry', 'Thu lại']]};
  }
  if (matchesStep && ['waiting', 'rejected', 'timed_out'].includes(result)) {
    return {kind: 'failed', title: 'Cần thu lại', text: timedOut ? 'Đã hết thời gian chờ thu.' : 'Mẫu thu chưa đủ.',
      actions: [['prepare_capture_retry', 'Thu lại']]};
  }
  if (remotePress) {
    const [title, instruction] = captureInstruction(remotePress.snapshot, remotePress.context.phase);
    const actions = [['check_press', 'Đã bấm nút']];
    if (timedOut) actions.push(['resume_capture_retry', 'Tiếp tục chờ']);
    return {kind: 'waiting', title, text: timedOut ? 'Lượt chờ đã hết. Chọn “Tiếp tục chờ” nếu chưa bấm remote.' : instruction, actions};
  }
  if (data.phase === 'prepare') {
    const start = data.guidance?.remote_setup?.temperature ?? learningStartTemperature(data);
    return {kind: 'prepare', title: 'Chuẩn bị remote',
      text: `Chọn COOL, ${start}°C và quạt AUTO nếu có. Sau đó tắt remote bằng OFF/POWER.`,
      actions: [['learn_ready', 'Remote đã sẵn sàng']]};
  }
  if (timedOut) {
    return {kind: 'paused', title: 'Đã hết thời gian chờ thu', text: 'Mở lượt chờ mới trước khi bấm remote.',
      actions: [['resume_capture_retry', 'Tiếp tục chờ']]};
  }
  return null;
}

function retryPreparationText(data, step) {
  const paused = ['learn_retry', 'learn_reposition'].includes(data.phase);
  const start = data.learning_start_temperature ?? 25;
  let restore;
  if (Object.hasOwn(temperatureBeforeOffsets, step)) {
    const before = data.guidance?.temperature_step?.before ?? captureRetry?.before ?? start + temperatureBeforeOffsets[step];
    restore = `Đưa remote về ${before}°C, giữ COOL và mức quạt ban đầu.`;
  } else if (step === 'on') {
    restore = `Đặt remote ở COOL và ${start}°C, rồi tắt bằng OFF/POWER nếu remote đang bật.`;
  } else if (step === 'off') {
    restore = 'Nếu remote đang tắt, bật lại làm mát bằng COOL hoặc ON/POWER.';
  } else {
    const fanIndex = fanSteps.indexOf(step);
    const previous = fanIndex === 0 ? fanLevels[data.learning_fan] : fanLevels[fanIndex];
    const target = fanLevels[(fanIndex + 1) % fanLevels.length];
    const fan = previous && previous !== target ? `quạt về mức ${previous}` : 'quạt sang một mức khác';
    restore = `Chỉnh ${fan}, giữ COOL và nhiệt độ hiện tại.`;
  }
  const shield = paused ? '' : 'Che đầu phát hoặc hướng remote ra khỏi mắt thu. ';
  const retry = captureRetry?.resumeUnavailable ? ' ESP32 chưa mở lượt thu. Chọn lại “Bắt đầu thu lại”.' : '';
  return `${shield}${restore}${retry}`;
}

function captureRetryCommand(data, step, preparing) {
  const paused = ['learn_retry', 'learn_reposition'].includes(data.phase);
  if (preparing) {
    const canPause = data.learning_reposition_all_steps === true ||
      (data.learning_reposition_supported === true && Object.hasOwn(temperatureBeforeOffsets, step));
    if (!paused && canPause) {
      return 'learn_reposition';
    }
  } else {
    if (paused) return 'learn_retry';
    if (data.phase === 'learn_raw') return 'learn_reject';
  }
  return null;
}

async function updateCaptureRetry(step, preparing) {
  if (!current?.online || captureStep(current) !== step || !learningSteps.includes(step)) return;
  let updated = false;
  await perform(async () => {
    const original = current;
    const device = deviceIdentity(original);
    const wasPreparing = Boolean(captureRetry) || original.phase === 'learn_reposition';
    const query = remotePress ? '?' + new URLSearchParams(remotePress.context) : '';
    const sameStep = status => status.online && status.configuring && deviceIdentity(status) === device &&
      captureStep(status) === step && status.event?.slot === original.event?.slot &&
      status.learning_start_temperature === original.learning_start_temperature;
    let status = await api('/api/status' + query);
    for (let attempt = 0; attempt < 2 && sameStep(status); attempt += 1) {
      const action = captureRetryCommand(status, step, preparing);
      if (!action) break;
      try {
        const result = await api('/api/setup', {action, boot_id: status.boot_id, sequence: status.event.sequence});
        status = result.status;
        break;
      } catch (error) {
        // This firmware response rejects the command before changing the learning step.
        if (error.message !== staleSetupMessage) throw error;
        status = await api('/api/status' + query);
      }
    }

    const resumeUnavailable = !preparing && wasPreparing && status.phase !== step;
    captureRetry = null;
    if (sameStep(status) && (preparing || resumeUnavailable)) {
      const before = original.guidance?.temperature_step?.before ?? remotePress?.snapshot.guidance?.temperature_step?.before;
      captureRetry = {device, step, resumeUnavailable, before};
    }
    if (deviceIdentity(status) === device) applyCaptureResult(status, status.press_feedback);
    if (remotePress?.result !== 'received') remotePress = null;
    render(status);
    updated = true;
  });
  if (updated) $('profile-actions').querySelector('button')?.focus({preventScroll: true});
}

function fillProfileSlots(target) {
  const old = target.dataset.chosen ? target.value : '';
  target.replaceChildren();
  for (let slot = 0; slot < 8; slot++) {
    const saved = profileRows.find(row => row.slot === slot);
    target.add(option(slot, `Ô ${slot + 1} · ${saved ? saved.name : 'Trống'}`));
  }
  const available = Array.from({length: 8}, (_, slot) => slot)
    .find(slot => !profileRows.some(row => row.slot === slot)) ?? 0;
  target.value = old || String(available);
}

function catalogSearchKey(text) {
  return String(text).normalize('NFD').replace(/\p{M}/gu, '').replace(/đ/gi, 'd')
    .toLowerCase().replace(/[^a-z0-9]/g, '');
}

function catalogBrands() {
  const brands = new Set(catalogEntries.flatMap(entry => entry.brand.split('/').map(brand => brand.trim())));
  brands.delete('OEM');
  if (brands.has('Mitsubishi Electric') && brands.has('Mitsubishi Heavy')) brands.add('Mitsubishi');
  return [...brands].sort((a, b) => a.localeCompare(b, 'vi'));
}

function entriesForBrand(brand) {
  return catalogEntries.filter(entry => entry.brand.split('/').some(part => part.trim() === brand) ||
    (brand === 'Mitsubishi' && entry.brand.startsWith('Mitsubishi ')));
}

function updateProfileSelection(form) {
  const brand = form.elements.namedItem('brand').value;
  const knownBrand = brand && !brand.startsWith('__');
  const entries = knownBrand ? entriesForBrand(brand) : [];
  const selected = entries.find(entry => entry.id === form.dataset.modelId);
  const custom = form.elements.namedItem('custom_brand').value.trim();
  const knownCustom = catalogBrands().find(value => catalogSearchKey(value) === catalogSearchKey(custom));
  form.elements.namedItem('selector').value = selected ? selected.id : knownBrand ? `brand:${brand}` :
    brand === '__other__' && custom ? knownCustom ? `brand:${knownCustom}` : custom : brand ? 'auto' : '';
  form.querySelector('[data-custom-brand]').hidden = brand !== '__other__';
  form.querySelector('[data-model-picker]').hidden = !knownBrand;
  form.querySelector('[data-model-summary]').textContent = selected ?
    `Model đã chọn: ${selected.model_aliases.join(' / ')}` : `Đang chọn theo hãng: ${brand}`;
  const note = form.querySelector('[data-profile-route]');
  note.classList.toggle('needs-model', Boolean(brand && (!knownBrand || selected?.common_encoder === false)));
  note.textContent = !brand ? (catalogFailed ?
    'Chưa tải được danh sách hãng. Bạn có thể chọn Hãng khác để học từ remote, hoặc tải lại trang để thử lại.' :
    'Chọn hãng trên tem máy. Bạn có thể bỏ qua model nếu chưa biết.') :
    !knownBrand ? 'Chưa xác định được bộ mã theo hãng. Nếu còn remote dùng được, bot có thể hướng dẫn học trực tiếp. Nếu đã mất remote, cần tìm lại hãng/model hoặc bổ sung bộ mã phù hợp.' :
    selected?.common_encoder === false ? 'Model này hiện cần remote để học; chưa có bộ mã phát để dò khi mất remote.' :
    selected ? 'Model giúp thu hẹp bộ mã cần thử. Bot sẽ hỏi bạn còn remote dùng được hay không ở bước tiếp theo.' :
    'Chưa biết model vẫn tiếp tục được. Nếu mất remote, bot sẽ thử từng bộ mã có sẵn của hãng và chờ bạn xác nhận.';
  for (const button of form.querySelectorAll('[data-model-id]')) {
    const chosen = button.dataset.modelId === selected?.id;
    button.setAttribute('aria-pressed', String(chosen));
    button.querySelector('[data-selection-label]').textContent = chosen ? '✓ Đã chọn' : 'Chọn';
  }
  const useBrand = form.querySelector('[data-use-brand]');
  useBrand.setAttribute('aria-pressed', String(!selected));
  useBrand.textContent = selected ? 'Chọn theo hãng · Bỏ qua model' : '✓ Đang chọn theo hãng · Không cần model';
  const imported = form.querySelector('[id$="import-funiki"]');
  imported.hidden = current?.virtual_remote === true || brand !== 'Funiki';
}

function renderModelResults(form) {
  const brand = form.elements.namedItem('brand').value;
  const query = catalogSearchKey(form.elements.namedItem('model_search').value);
  const entries = entriesForBrand(brand).filter(entry => entry.model_aliases.length);
  const matching = entries.filter(entry => !query ||
    [entry.id, ...entry.model_aliases].some(value => catalogSearchKey(value).includes(query)));
  const results = form.querySelector('[data-model-results]');
  results.replaceChildren();
  for (const entry of matching) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'model-result';
    button.dataset.modelId = entry.id;
    const label = document.createElement('strong');
    const aliases = entry.model_aliases.join(' / ');
    const variants = entries.filter(other => other.model_aliases.join(' / ') === aliases);
    label.textContent = aliases + (variants.length > 1 ? ` · Biến thể ${variants.indexOf(entry) + 1}` : '');
    const hint = document.createElement('small');
    hint.textContent = entry.common_encoder === false ? 'Cần remote để học' : 'Cần thử và xác nhận trên máy';
    const choice = document.createElement('span');
    choice.className = 'model-selection-label';
    choice.dataset.selectionLabel = '';
    button.append(label, hint, choice);
    button.onclick = () => {
      form.dataset.modelId = entry.id;
      updateProfileSelection(form);
    };
    results.append(button);
  }
  if (!matching.length) {
    const empty = document.createElement('p');
    empty.className = 'model-empty';
    empty.textContent = query ? 'Chưa có model khớp mã bạn nhập. Chọn theo hãng để tiếp tục; không cần chọn một mã gần giống.' :
      'Danh sách chưa có tên model cụ thể của hãng này. Bạn có thể chọn theo hãng để tiếp tục.';
    results.append(empty);
  }
  updateProfileSelection(form);
}

function populateProfileBrands(form) {
  const select = form.elements.namedItem('brand');
  const chosen = select.value;
  const brands = catalogBrands();
  select.replaceChildren(option('', catalogLoaded ? 'Chọn hãng trên tem máy' :
    catalogFailed ? 'Chưa tải được danh sách hãng' : 'Đang tải danh sách hãng…'));
  if (brands.length) {
    const group = document.createElement('optgroup');
    group.label = 'Hãng có trong danh mục';
    for (const brand of brands) group.append(option(brand, brand === 'Mitsubishi' ? 'Mitsubishi · Chưa rõ dòng' : brand));
    select.append(group);
  }
  const other = document.createElement('optgroup');
  other.label = 'Chưa tìm thấy hãng của bạn';
  other.append(option('__other__', 'Hãng khác / không có trong danh sách'), option('__unknown__', 'Chưa biết hãng'));
  select.append(other);
  select.value = brands.includes(chosen) || chosen.startsWith('__') ? chosen : '';
  renderModelResults(form);
}

async function loadCatalog() {
  try {
    const data = await api('/api/catalog');
    if (!Array.isArray(data.entries) || !data.entries.length) throw new Error('Chưa có danh mục.');
    catalogEntries = data.entries;
    catalogLoaded = true;
  } catch {
    catalogFailed = true;
  }
  document.querySelectorAll('form[data-profile-form]').forEach(form => {
    if (!form.closest('[data-retired="true"]')) populateProfileBrands(form);
  });
}

function bindProfileForm(form) {
  const slotInput = form.elements.namedItem('slot');
  const startInput = form.elements.namedItem('start_temperature');
  try {
    const saved = Number(localStorage.getItem('ac-learning-start'));
    if (Number.isInteger(saved) && saved >= 17 && saved <= 28) startInput.value = saved;
  } catch {}
  const updateStart = () => {
    const start = Number(startInput.value);
    form.querySelector('[data-start-temperature-note]').textContent = Number.isInteger(start) && start >= 17 && start <= 28 ?
      `Chuỗi học: ${start} → ${start+1} → ${start+2} → ${start+1} → ${start}°C. Điểm bắt đầu học không giới hạn nhiệt độ điều khiển sau này.` :
      'Chọn từ 17 đến 28°C để còn hai bước tăng nhiệt độ.';
    if (Number.isInteger(start) && start >= 17 && start <= 28) {
      try { localStorage.setItem('ac-learning-start', String(start)); } catch {}
    }
  };
  startInput.oninput = updateStart;updateStart();
  slotInput.onchange = () => { slotInput.dataset.chosen = 'true'; };
  form.elements.namedItem('brand').onchange = () => {
    delete form.dataset.modelId;
    form.elements.namedItem('model_search').value = '';
    form.querySelector('.model-browser').open = false;
    renderModelResults(form);
  };
  form.elements.namedItem('custom_brand').oninput = () => updateProfileSelection(form);
  form.elements.namedItem('model_search').oninput = () => renderModelResults(form);
  form.querySelector('[data-use-brand]').onclick = () => {
    delete form.dataset.modelId;
    updateProfileSelection(form);
  };
  populateProfileBrands(form);
  form.onsubmit = event => {
    event.preventDefault();
    updateProfileSelection(form);
    const selector = form.elements.namedItem('selector').value;
    const name = form.elements.namedItem('name').value.trim();
    const error = form.querySelector('[data-profile-error]');
    error.hidden = true;
    if (!selector || !name || new TextEncoder().encode(selector).length > 31 || new TextEncoder().encode(name).length > 47) {
      error.textContent = 'Bạn chọn hãng và đặt tên máy ngắn hơn nhé. Tên có dấu chiếm nhiều ký tự lưu hơn.';
      error.hidden = false;
      return;
    }
    const slot = Number(slotInput.value);
    if (profileRows.some(row => row.slot === slot) && !confirm('Lưu đè hồ sơ ở ô này sau khi thiết lập xong?')) return;
    setup('setup_start', {slot, selector, name, start_temperature: Number(startInput.value)}, 'Tạo hồ sơ điều hòa');
  };
  form.querySelector('[id$="import-funiki"]').onclick = () => {
    const slot = Number(slotInput.value);
    if (profileRows.some(row => row.slot === slot) && !confirm('Thay hồ sơ ở ô này bằng mẫu Funiki?')) return;
    setup('import_funiki', {slot}, 'Dùng mẫu Funiki đã thu');
  };
}

let profileFormOpen = false;

function controlCapabilityText(data) {
  const caps = data.capabilities;
  if (!caps) return '';
  if (caps.backend === 'raw') return ' Hồ sơ này chỉ dùng được những tổ hợp nhiệt độ/quạt đã học; khi chưa có mẫu, mình sẽ báo rõ để bạn bổ sung.';
  const limits = Number.isInteger(caps.temp_min) && Number.isInteger(caps.temp_max) ?
    ` Hồ sơ hỗ trợ ${caps.temp_min}–${caps.temp_max}°C.` : '';
  return limits + (caps.power_policy === 'needs_power_sync' ?
    ' Remote này cần biết trạng thái bật/tắt trước đó; hãy xác nhận theo máy thực tế khi được hỏi.' : '');
}

function option(value, label) {
  return new Option(label, value);
}

function updateProfileList() {
  const select = $('profile-select');
  const slot = current?.state?.slot ?? -1;
  select.replaceChildren(option('', 'Chọn hồ sơ'));
  for (const row of profileRows) select.add(option(row.slot, `${row.name} · Ô ${row.slot + 1}`));
  select.value = profileRows.some(row => row.slot === slot) ? String(slot) : '';
  document.querySelectorAll('form[data-profile-form]:not([data-retired]) select[name="slot"]')
    .forEach(target => { if (!target.closest('[data-retired="true"]')) fillProfileSlots(target); });
}

function deviceIdentity(data) {
  return JSON.stringify([data?.config?.device_url, data?.boot_id]);
}

function supportsProfiles(data) {
  return data?.virtual_remote === true || (data?.config?.mode === 'hardware' && data.firmware === multi);
}

function render(data) {
  const previous = current;
  const changedDevice = current && data.online && current.online && deviceIdentity(current) !== deviceIdentity(data);
  const step = captureStep(data);
  if (captureRetry && data.online && (captureRetry.device !== deviceIdentity(data) || captureRetry.step !== step)) {
    captureRetry = null;
  }
  if (previous?.phase === 'discover_feedback' && (data.phase !== 'discover_feedback' || changedDevice)) {
    $('climate-notifications').querySelectorAll('.climate-toast a[href="#profile-actions"]')
      .forEach(link => link.closest('.climate-toast').remove());
  }
  if (remotePress && (data.config.device_url !== remotePress.deviceUrl ||
      (data.online && (!supportsProfiles(data) || data.boot_id !== remotePress.context.boot_id)))) {
    remotePress = null;
  }
  const simulated = data.config.mode === 'simulation';
  const demo = data.config.demo === true;
  const state = data.state || {};
  const online = data.online;
  const smart = online && supportsProfiles(data);
  const phase = data.phase || 'idle';
  if (!remotePress && !captureRetry && smart && (learningSteps.includes(phase) || phase === 'learn_raw') && learningSteps.includes(step)) {
    remotePress = {context: {boot_id: data.boot_id, phase: step, sequence: data.event?.sequence,
      capture_sequence: Number.isInteger(data.capture?.sequence) ? data.capture.sequence : 0},
      deviceUrl: data.config.device_url, snapshot: data, result: null};
  }
  current = data;
  const view = smart ? learningView(data) : null;
  const choosingRemote = smart && data.storage_ready && data.configuring && phase === 'remote_choice';
  const badge = simulated ? 'Mô phỏng' : online ? 'Đã kết nối' : 'Mất kết nối';
  const banner = $('mode-banner');
  $('open-settings').hidden = demo;
  banner.hidden = demo || (online && !simulated);
  $('edit-connection').closest('details').hidden = demo;
  banner.className = `mode-banner${simulated ? '' : online ? ' hardware' : ' offline'}`;
  banner.querySelector('.banner-mark').textContent = simulated ? 'M' : online ? '✓' : '!';
  $('connect-banner').textContent = simulated ? 'Kết nối ESP32 ↗' : online ? 'Thiết lập ↗' : 'Kết nối lại ↗';
  banner.querySelector('strong').textContent = badge;
  banner.querySelector(':scope > div > span').textContent = simulated ? 'Thử các lệnh trên máy tính.' :
    online ? (state.profile || 'Chọn hồ sơ để điều khiển.') : data.message;
  $('connection-badge').textContent = simulated ? 'Dữ liệu mô phỏng' : badge;
  $('connection-badge').className = `room-status ${online && !simulated ? 'good' : 'warn'}`;
  $('temperature').textContent = Number.isFinite(state.temperature) ? state.temperature : '—';
  $('power-label').textContent = state.power === true ? (demo ? 'Đang bật' : 'Yêu cầu bật') :
    state.power === false ? (demo ? 'Đang tắt' : 'Yêu cầu tắt') : 'Chưa rõ trạng thái';
  $('power-badge').className = `room-status${state.power === true ? ' good' : ''}`;
  $('climate-detail').textContent = state.profile || 'Chưa chọn hồ sơ';
  if (changedDevice || data.config.device_url !== previous?.config.device_url ||
      (online && state.slot !== previous?.state?.slot)) {
    setpointEdited = fanEdited = false;
  }
  const limits = data.capabilities || {};
  const setpoint = $('setpoint-input');
  setpoint.min = Number.isInteger(limits.temp_min) ? limits.temp_min : 16;
  setpoint.max = Number.isInteger(limits.temp_max) ? limits.temp_max : 30;
  if (!setpointEdited) setpoint.value = Number.isFinite(state.temperature) ? state.temperature : '';
  const fan = $('fan-input');
  for (const option of fan.options) {
    option.disabled = Number.isInteger(limits.fan_mask) && !(limits.fan_mask & (1 << Number(option.value)));
  }
  if (!fanEdited || fan.selectedOptions[0]?.disabled) {
    const supported = [...fan.options].filter(option => !option.disabled);
    fan.value = supported.find(option => Number(option.value) === state.fan)?.value || supported[0]?.value || '';
    fanEdited = false;
  }
  $('state-note').textContent = simulated ? 'Dữ liệu mô phỏng' : 'Trạng thái theo lệnh đã gửi';
  $('device-address').textContent = data.config.device_url || 'Chưa cấu hình';
  $('connection-state').textContent = badge;
  $('connection-error').hidden = online;
  $('connection-error').textContent = data.message || '';
  $('last-update').textContent = `Cập nhật ${new Date().toLocaleTimeString('vi-VN')}`;
  const profilesReady = loadedDevice === deviceIdentity(data);
  const canChooseProfile = smart && data.storage_ready && profilesReady;
  const configuring = setupInProgress(data);
  $('profile-picker').hidden = !smart || !data.storage_ready || configuring || !profilesReady;
  if (configuring) profileFormOpen = false;
  const creating = canChooseProfile && !configuring && profileFormOpen;
  $('profile-form').hidden = !creating;
  $('profile-tab-label').textContent = configuring ? 'Tiếp tục thiết lập' : 'Tạo hồ sơ';
  $('create-profile').hidden = !canChooseProfile || configuring;
  $('create-profile').textContent = creating ? 'Đóng biểu mẫu' : 'Tạo hồ sơ';
  $('create-profile').setAttribute('aria-expanded', String(creating));
  const showRawCarrier = smart && !configuring && state.raw_needs_carrier;
  if (showRawCarrier && $('raw-form').hidden) $('learn-panel').open = true;
  $('raw-form').hidden = !showRawCarrier;
  if (smart && document.activeElement !== $('profile-select')) {
    $('profile-select').value = profileRows.some(row => row.slot === state.slot) ? String(state.slot) : '';
  }
  const profileActions = $('profile-actions');
  const focusedLabel = profileActions.contains(document.activeElement) ? document.activeElement.textContent : '';
  const virtualPress = data.virtual_remote && view?.kind === 'waiting' && phase === remotePress?.context.phase;
  const panel = JSON.stringify([smart, data.storage_ready, view || [phase, data.event], state.slot,
    !configuring && profilesReady, data.configuring, data.capabilities, virtualPress]);
  if (panel !== lastPanel) {
    lastPanel = panel;
    const event = data.event || {};
    profileActions.parentElement.classList.toggle('choosing-remote', choosingRemote);
    $('profile-heading').textContent = view?.title || (choosingRemote ? 'Chọn cách thiết lập' : 'Quản lý hồ sơ');
    $('profile-heading').parentElement.dataset.captureResult = view?.kind || '';
    let actions = [];
    let instruction = 'Kết nối ESP32 chạy SmartIR Multi-AC để thiết lập hồ sơ.';
    if (smart && !data.storage_ready) {
      instruction = 'Khởi tạo vùng lưu hồ sơ trên ESP32 trước khi thêm máy.';
      actions = [['init', 'Chuẩn bị vùng lưu hồ sơ']];
    } else if (smart && configuring) {
      if (choosingRemote) {
        const noCodes = event.code === 'NO_CATALOG_CANDIDATE';
        instruction = noCodes ? 'Chưa có mã để dò cho hãng hoặc model này.' : '';
        actions = [['remote_yes', 'Học từ remote', 'Có remote điều khiển được máy']];
        if (!noCodes) actions.push(['remote_no', 'Dò mã điều hòa', 'Không có remote dùng được']);
      } else if (view) {
        instruction = view.text || '';
        actions = [...view.actions];
      } else {
        instruction = guideText(data) || 'Làm theo bước hiện tại.';
        actions = [...(phaseButtons[phase] || [])];
      }
      if (data.configuring && view?.kind !== 'received') actions.push(['cancel_setup', 'Dừng thiết lập']);
    } else if (smart && !profilesReady) {
      instruction = 'Đang đọc danh sách hồ sơ.';
    } else if (smart) {
      instruction = state.profile ? controlCapabilityText(data).trim() : 'Chọn hồ sơ có sẵn hoặc tạo hồ sơ mới để điều khiển máy.';
      if (['previous_power_unknown', 'POWER_SYNC_REQUIRED'].includes(event.code) ||
          data.capabilities?.power_policy === 'needs_power_sync' && state.power == null) actions = [['sync_on', 'Máy đang bật'], ['sync_off', 'Máy đang tắt']];
      if (event.code === 'DISCOVERY_EXHAUSTED') instruction = event.message;
    }
    $('profile-instruction').textContent = instruction;
    $('profile-instruction').hidden = !instruction;
    profileActions.replaceChildren(...actions.map(([action, label, description]) => {
      const button = document.createElement('button');
      button.type = 'button';
      if (description) {
        button.className = 'secondary-button profile-method';
        const title = document.createElement('strong');
        title.id = `profile-method-${action}`;
        title.textContent = label;
        const detail = document.createElement('span');
        detail.id = `${title.id}-description`;
        detail.textContent = description;
        button.setAttribute('aria-labelledby', title.id);
        button.setAttribute('aria-describedby', detail.id);
        button.append(title, detail);
      } else {
        button.className = choosingRemote ? 'text-button' :
          view?.actions[0][0] === action ? 'room-button' : 'secondary-button';
        button.textContent = label;
      }
      button.onclick = event => {
        if (action === 'check_press' || action === 'next_capture') {
          if (event.detail > 1) return;
          return action === 'check_press' ? checkPress() : nextCapture();
        }
        if (action === 'prepare_capture_retry') return updateCaptureRetry(step, true);
        if (action === 'resume_capture_retry') return updateCaptureRetry(step, false);
        if (action === 'init' && !confirm('Khởi tạo có thể xóa dữ liệu trong phân vùng FFat. Tiếp tục?')) return;
        setup(action);
      };
      return button;
    }));
    if (virtualPress) {
      const virtual = document.createElement('button');
      virtual.type = 'button';
      virtual.className = 'secondary-button';
      virtual.dataset.virtualPress = '';
      virtual.textContent = 'Mô phỏng bấm nút remote';
      virtual.onclick = pressVirtualRemote;
      profileActions.append(virtual);
    }
  }
  updateBusy();
  if (focusedLabel && !profileActions.contains(document.activeElement)) {
    const buttons = [...profileActions.querySelectorAll('button:not(:disabled):not([hidden])')];
    (buttons.find(button => button.textContent === focusedLabel) || buttons[0])?.focus({preventScroll: true});
  }
  window.dispatchEvent(new CustomEvent('room-ac-status', {detail: data}));
}

function updateBusy() {
  for (const button of $('profile-actions').querySelectorAll('button')) {
    button.disabled = busy || !token || account?.role === 'viewer';
  }
  const controlReady = (current?.config?.mode === 'simulation' && !current.config.demo) ||
    (current?.online && !setupInProgress(current) && Number.isInteger(current.state?.slot) && current.state.slot >= 0);
  document.querySelectorAll('[data-climate], .quick-setting input, .quick-setting select, .quick-setting button')
    .forEach(control => { control.disabled = busy || !token || !controlReady || account?.role === 'viewer'; });
  if (!$('fan-input').value) {
    $('fan-input').disabled = true;
    $('quick-fan').querySelector('button').disabled = true;
  }
  const selected = profileRows.find(row => row.slot === Number($('profile-select').value));
  $('delete-profile').disabled = busy || !token || !current?.online || setupInProgress(current) ||
    $('profile-select').value === '' || !selected || !Number.isInteger(selected.generation);
  $('create-profile').disabled = busy || !token || account?.role === 'viewer' || !current?.online ||
    (!setupInProgress(current) && (!current?.storage_ready || loadedDevice !== deviceIdentity(current)));
  $('profile-form').querySelectorAll('.profile-form-footer button').forEach(button => {
    button.disabled = $('create-profile').disabled;
  });
}

function schedule() {
  clearTimeout(timer);
  timer = setTimeout(refresh, document.hidden ? 5000 : setupInProgress(current) ? 700 : 2800);
}

async function loadProfiles() {
  if (!current?.online || !supportsProfiles(current)) return;
  const identity = deviceIdentity(current);
  const result = await api('/api/profiles');
  if (identity !== deviceIdentity(current)) return;
  profileRows = result.profiles;
  loadedDevice = identity;
  updateProfileList();
  render(current);
}

async function refresh() {
  if (busy) return schedule();
  const prior = current;
  const press = remotePress;
  try {
    const query = press ? '?' + new URLSearchParams(press.context) : '';
    const data = await api('/api/status' + query);
    if (busy || current !== prior) return;
    if (press && press === remotePress) applyCaptureResult(data, data.press_feedback);
    if (!remotePress && prior?.configuring && data.online && !data.configuring && data.event?.code === 'PROFILE_LEARNED_SAVED') {
      showNotice('Đã lưu hồ sơ', data.state?.profile || 'Hồ sơ điều hòa', false, '#learn-panel');
    }
    render(data);
    const key = JSON.stringify([data.config.device_url, data.boot_id, data.state?.slot, data.state?.profile,
      data.capabilities?.generation, data.storage_ready]);
    if (key !== profileKey && supportsProfiles(data) && data.online) {
      await loadProfiles();
      profileKey = key;
    }
  } catch {
    if (!busy && current) render({...current, online: false, state: null,
      message: 'Máy chủ local mất kết nối.'});
    if (!busy) $('last-update').textContent = 'Đang chờ kết nối máy chủ';
  } finally { schedule(); }
}

function requestId() {
  return Array.from(crypto.getRandomValues(new Uint8Array(16)), byte => byte.toString(16).padStart(2, '0')).join('');
}

async function perform(task) {
  if (busy || !token) return;
  busy = true;
  clearTimeout(timer);
  updateBusy();
  try { await task(); }
  catch (error) { showNotice('Thao tác chưa hoàn tất', error.message, true); }
  finally { busy = false; updateBusy(); schedule(); }
}

function pressVirtualRemote() {
  if (!current?.virtual_remote || !remotePress || remotePress.result === 'received') return;
  perform(async () => {
    const data = await api('/api/preview/press', remotePress.context);
    applyCaptureResult(data, data.press_feedback);
    render(data);
  });
}

function showNotice(title, detail, error = false, target = '#activity-history') {
  const list = $('climate-notifications');
  const item = document.createElement('div');
  item.className = `climate-toast${error ? ' error' : ''}`;
  const header = document.createElement('div');
  header.className = 'climate-toast-header';
  const heading = document.createElement('strong');
  heading.textContent = title;
  const close = document.createElement('button');
  close.type = 'button';
  close.className = 'climate-toast-close';
  close.setAttribute('aria-label', 'Đóng thông báo');
  close.textContent = '×';
  header.append(heading, close);
  const message = document.createElement('p');
  message.textContent = detail;
  const history = document.createElement('a');
  history.href = target;
  const profileLinks = {'#learn-panel': 'Mở hồ sơ', '#profile-actions': 'Chọn kết quả'};
  history.textContent = profileLinks[target] || 'Xem lịch sử';
  if (profileLinks[target]) history.onclick = () => { $('learn-panel').open = true; };
  item.append(header, message, history);
  while (list.childElementCount >= 3) list.firstElementChild.remove();
  list.append(item);
  const expiry = setTimeout(() => item.remove(), 5000);
  close.onclick = () => {
    clearTimeout(expiry);
    item.remove();
  };
}

function control(action, value) {
  perform(async () => {
    try {
      const data = await api('/api/control', {action, value});
      if (action === 'temperature') setpointEdited = false;
      showNotice(data.action, data.message);
      render(data.status);
    } catch (error) {
      showNotice('Điều hòa · Lệnh chưa hoàn tất', error.message, true);
      const status = await api('/api/status').catch(() => null);
      if (status) render(status);
    }
  });
}

function applyCaptureResult(status, result, checked = false) {
  if (!remotePress || !result || remotePress.result === 'received') return;
  const context = remotePress.context;
  const next = context.phase === 'temp_down_2' ? 'fan_choice' : learningSteps[learningSteps.indexOf(context.phase) + 1];
  const sequenceAdvance = (status.event?.sequence - context.sequence) >>> 0;
  // The next step can already have a pending RAW sample when the browser reads the ESP32.
  const nextStepPending = result.outcome === 'step_changed' && ['learn_raw', 'learn_reposition'].includes(status.phase) &&
    next && status.event?.step === next && sequenceAdvance > 0 && sequenceAdvance < 0x80000000;
  if (result.received || nextStepPending) {
    remotePress.result = 'received';
  } else if (['session_changed', 'step_changed', 'reposition'].includes(result.outcome)) {
    remotePress = null;
  } else if (checked) {
    remotePress.result = result.outcome;
  }
}

async function checkPress() {
  if (!remotePress || remotePress.result === 'received') return;
  let checked = false;
  await perform(async () => {
    const context = remotePress.context;
    let {status, result} = await api('/api/setup/check-press', context);
    if (!status.virtual_remote && ['waiting', 'rejected'].includes(result.outcome)) {
      // Let an IR frame still arriving at the receiver finish before reporting a failed attempt.
      await new Promise(resolve => setTimeout(resolve, 250));
      ({status, result} = await api('/api/setup/check-press', context));
    }
    applyCaptureResult(status, result, !status.virtual_remote || result.outcome !== 'waiting');
    render(status);
    checked = true;
  });
  if (checked) $('profile-actions').querySelector('button')?.focus({preventScroll: true});
}

async function nextCapture() {
  if (remotePress?.result !== 'received') return;
  let advanced = false;
  await perform(async () => {
    const status = await api('/api/status');
    if (status.online) {
      remotePress = null;
      advanced = true;
    }
    render(status);
    if (status.online && !status.configuring) await loadProfiles();
  });
  if (advanced) ($('profile-actions').querySelector('button') || $('profiles-heading')).focus({preventScroll: true});
}

async function setup(action, fields = {}) {
  let focusActions = false;
  await perform(async () => {
    const {boot_id, event} = current;
    let data;
    try {
      data = await api('/api/setup', {action, boot_id, sequence: event.sequence, ...fields});
    } catch (error) {
      if (action !== 'remote_no') throw error;
      const status = await api('/api/status').catch(() => null);
      if (status?.boot_id !== boot_id || status.phase !== 'remote_choice' || status.event?.code !== 'NO_CATALOG_CANDIDATE') throw error;
      render(status);
      focusActions = true;
      return;
    }
    captureRetry = null;
    remotePress = null;
    render(data.status);
    if (action === 'discover_try' && data.result.ir_sent === true) {
      showNotice('Đã phát tín hiệu IR thử để dò mã',
        'Quan sát điều hòa. Chọn “Máy đã bật” để lưu mã này hoặc “Máy chưa bật” để chuẩn bị mẫu tiếp theo.',
        false, '#profile-actions');
    }
    if (['discover_yes', 'discover_save'].includes(action) && data.status.event?.code === 'PROFILE_MATCHED_SAVED') {
      showNotice('Đã lưu mã điều hòa', data.status.state?.profile || 'Đã lưu mẫu bạn vừa xác nhận.', false, '#learn-panel');
    }
    if (['select', 'import_funiki', 'discover_yes', 'discover_save', 'learn_save', 'init', 'delete'].includes(action)) await loadProfiles();
    focusActions = ['setup_start', 'remote_yes', 'remote_no', 'learn_ready', 'learn_accept', 'learn_fans', 'learn_skip'].includes(action);
  });
  if (focusActions) $('profile-actions').querySelector('button')?.focus({preventScroll: true});
}

document.querySelectorAll('[data-climate]').forEach(button => {
  button.onclick = () => control(button.dataset.climate, JSON.parse(button.dataset.value));
});
$('setpoint-input').oninput = () => { setpointEdited = true; };
$('fan-input').onchange = () => { fanEdited = true; };
$('quick-setpoint').onsubmit = event => {
  event.preventDefault();
  const input = $('setpoint-input');
  if (input.disabled || !input.reportValidity()) return;
  control('temperature', input.valueAsNumber);
};
$('quick-fan').onsubmit = event => {
  event.preventDefault();
  const select = $('fan-input');
  if (select.disabled || !select.value || select.selectedOptions[0].disabled) return;
  fanEdited = false;
  control('fan', Number(select.value));
};
$('climate-profiles').onclick = () => { $('learn-panel').open = true; };
function showProfileForm(visible) {
  profileFormOpen = visible;
  render(current);
  if (visible) $('profile-name').focus();
}

$('profile-tab').onclick = event => {
  if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
  event.preventDefault();
  const panel = $('learn-panel');
  panel.open = true;
  panel.scrollIntoView({block: 'start'});
  const create = $('create-profile');
  if (setupInProgress(current)) {
    ($('profile-actions').querySelector('button') || $('profiles-heading')).focus({preventScroll: true});
  } else if (create.hidden || create.disabled) {
    $('profiles-heading').focus({preventScroll: true});
  } else {
    showProfileForm(true);
  }
};
$('create-profile').onclick = () => {
  if (setupInProgress(current)) {
    $('profile-actions').querySelector('button')?.focus();
    return;
  }
  showProfileForm(!profileFormOpen);
};
$('profile-select').onchange = event => {
  if (event.target.value !== '') setup('select', {slot: Number(event.target.value)});
};
$('refresh-profiles').onclick = () => perform(loadProfiles);
function openDeleteProfile(slot) {
  if (busy || !current?.online || setupInProgress(current)) return;
  const row = profileRows.find(item => item.slot === slot);
  if (!row || !Number.isInteger(row.generation)) return;
  deleteTarget = {...row, boot_id: current.boot_id, sequence: current.event.sequence};
  $('delete-profile-description').textContent = `Xóa “${row.name}” ở ô ${row.slot + 1} cùng các mẫu remote đã học?`;
  $('delete-profile-error').hidden = true;
  $('delete-profile-dialog').showModal();
  $('cancel-delete-profile').focus();
}
$('delete-profile').onclick = () => {
  if ($('profile-select').value !== '') openDeleteProfile(Number($('profile-select').value));
};
$('cancel-delete-profile').onclick = () => { $('delete-profile-dialog').close(); deleteTarget = null; };
$('delete-profile-dialog').addEventListener('cancel', event => {
  if (busy) event.preventDefault();
  else deleteTarget = null;
});
$('delete-profile-form').onsubmit = event => {
  event.preventDefault();
  const target = deleteTarget;
  if (!target || busy) return;
  perform(async () => {
    $('confirm-delete-profile').disabled = true;
    $('cancel-delete-profile').disabled = true;
    try {
      const data = await api('/api/setup', {action: 'delete', slot: target.slot, name: target.name,
        generation: target.generation, confirm: true, boot_id: target.boot_id, sequence: target.sequence});
      $('delete-profile-dialog').close();deleteTarget = null;
      remotePress = null;
      showNotice('Đã xóa hồ sơ', target.name, false, '#learn-panel');
      render(data.status);
      await loadProfiles();
    } catch (error) {
      $('delete-profile-error').textContent = error.message;
      $('delete-profile-error').hidden = false;
    } finally {
      $('confirm-delete-profile').disabled = false;
      $('cancel-delete-profile').disabled = false;
    }
  });
};
bindProfileForm($('profile-form'));
$('profile-start-temperature').addEventListener('invalid', () => { $('profile-advanced').open = true; });
$('raw-form').onsubmit = event => {
  event.preventDefault();
  setup('raw_config', {slot: current.state.slot, value: Number($('raw-carrier').value)});
};

function hardwareFields() {
  const hardware = $('connection-mode').value === 'hardware';
  $('hardware-fields').hidden = !hardware;
  $('device-url').required = hardware;
}

function openSettings() {
  if (!current || busy || current.config.demo || (account && account.role !== 'admin')) return;
  $('connection-mode').value = current.config.mode;
  $('device-url').value = current.config.device_url;
  $('api-key').value = '';
  $('api-key').placeholder = current.config.has_api_key ? 'Để trống để giữ khóa hiện tại' : 'Nhập khóa từ firmware';
  $('settings-message').textContent = '';
  hardwareFields();
  $('settings-dialog').showModal();
}
for (const id of ['open-settings', 'connect-banner', 'edit-connection']) $(id).onclick = openSettings;
$('close-settings').onclick = () => $('settings-dialog').close();
$('connection-mode').onchange = hardwareFields;
$('settings-form').onsubmit = event => {
  event.preventDefault();
  perform(async () => {
    $('save-settings').disabled = true;
    $('settings-message').textContent = 'Đang kiểm tra kết nối…';
    try {
      const data = await api('/api/config', {mode: $('connection-mode').value,
        device_url: $('device-url').value.trim(), api_key: $('api-key').value || null});
      $('api-key').value = '';
      profileRows = [];
      delete $('profile-slot').dataset.chosen;
      profileKey = loadedDevice = '';
      updateProfileList();
      render(data);
      if (data.online) {
        $('settings-dialog').close();
        await loadProfiles();
      } else $('settings-message').textContent = data.message;
    } catch (error) { $('settings-message').textContent = error.message; }
    finally { $('save-settings').disabled = false; }
  });
};
const accountRoles = {viewer: 'Chỉ xem', operator: 'Điều khiển', admin: 'Quản trị'};
const accountDialog = $('account-dialog');
const accountStatus = $('account-status');

$('open-account').onclick = () => {
  accountStatus.textContent = '';
  accountDialog.showModal();
};
$('close-account').onclick = () => accountDialog.close();
$('header-sign-out').onclick = $('sign-out').onclick = async event => {
  const button = event.currentTarget;
  button.disabled = true;
  try {
    await api('/api/auth/logout', {});
    window.location.replace('/login');
  } catch (error) {
    if (accountDialog.open) accountStatus.textContent = error.message;
    else showNotice('Chưa đăng xuất được', error.message, true);
    button.disabled = false;
  }
};
$('create-account').onsubmit = async event => {
  event.preventDefault();
  const form = event.currentTarget;
  const fields = new FormData(form);
  const button = form.querySelector('button[type="submit"]');
  button.disabled = true;
  accountStatus.textContent = '';
  try {
    const created = await api('/api/auth/accounts', Object.fromEntries(fields));
    form.reset();
    accountStatus.textContent = `Đã tạo tài khoản ${created.username}.`;
    if ($('security-history').open) await loadSecurityHistory();
  } catch (error) {
    accountStatus.textContent = error.message;
  } finally {
    $('account-password').value = '';
    button.disabled = false;
  }
};
$('promote-account').onsubmit = async event => {
  event.preventDefault();
  const form = event.currentTarget;
  const button = form.querySelector('button');
  button.disabled = true;
  try {
    await api('/api/auth/promote', {username: form.elements.username.value.trim()});
    accountStatus.textContent = 'Đã cấp quyền. Người dùng đăng nhập lại để điều khiển.';
    form.reset();
  } catch (error) {
    accountStatus.textContent = error.message;
  } finally {
    button.disabled = false;
  }
};

async function loadSecurityHistory() {
  const list = $('security-events');
  try {
    const {events} = await api('/api/auth/audit');
    list.replaceChildren();
    for (const event of events) {
      const item = document.createElement('li');
      const time = new Date(event.time).toLocaleString('vi-VN');
      item.textContent = `${time} · ${event.username || 'Ẩn danh'} · ${event.event} · ${event.result}`;
      list.append(item);
    }
  } catch (error) {
    accountStatus.textContent = error.message;
  }
}
$('security-history').addEventListener('toggle', event => {
  if (event.currentTarget.open) loadSecurityHistory();
});

(async () => {
  updateBusy();
  try {
    const session = await api('/api/session');
    token = session.token;
    if (session.role) {
      account = session;
      document.body.dataset.role = account.role;
      $('open-account').hidden = false;
      $('header-sign-out').hidden = false;
      $('account-identity').textContent = `${account.username} · ${accountRoles[account.role]}`;
      $('account-admin').hidden = account.role !== 'admin';
    }
    updateProfileList();
    await refresh();
    await loadCatalog();
    if (session.role && !current?.config?.demo) window.dispatchEvent(new Event('room-guide-ready'));
  } catch (error) { showNotice('Thao tác chưa hoàn tất', error.message, true); }
})();
