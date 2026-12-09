'use strict';
const $ = id => document.getElementById(id);
const multi = 'smartir-multi-ac-chat-1';
let token = '', current, busy = false, timer, profileRows = [], profileKey = '', loadedDevice = '', lastPanel = '';
let remotePress = null;
let deleteTarget = null;
let account = null;
let setpointEdited = false, fanEdited = false;
let catalogEntries = [], catalogLoaded = false, catalogFailed = false;
const learningSteps = new Set(['on', 'temp_up_1', 'temp_up_2', 'temp_down_1', 'temp_down_2',
  'fan_low', 'fan_medium', 'fan_high', 'fan_auto', 'off']);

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
  remote_choice: [['remote_yes', 'Có'], ['remote_no', 'Không']],
  prepare: [['learn_ready', 'Remote đã sẵn sàng']],
  fan_choice: [['learn_fans', 'Có, học thêm quạt'], ['learn_skip', 'Không, bỏ qua']],
  learn_raw: [['learn_accept', 'Xác nhận mẫu RAW'], ['learn_reject', 'Thu lại']],
  learn_retry: [['learn_retry', 'Tiếp tục học']],
  learn_reposition: [['learn_retry', 'Bắt đầu thu lại']],
  learn_save: [['learn_save', 'Thử lưu hồ sơ lại']],
  discover_save: [['discover_save', 'Thử lưu hồ sơ lại']],
  discover_ready: [['discover_ready', 'Máy đang tắt']],
  discover_try: [['discover_try', 'Phát thử ON']],
  discover_feedback: [['discover_yes', 'Máy đã bật'], ['discover_no', 'Máy chưa bật'], ['discover_retry', 'Thử lại mẫu này']]
};
for (const phase of learningSteps) phaseButtons[phase] = [['check_press', 'Đã bấm nút']];

function learningDisplayData(data) {
  if (!remotePress) return data;
  if (data.phase === remotePress.context.phase) return data;
  if (data.phase === 'learn_retry' && data.event?.step === remotePress.context.phase) {
    const remembered = remotePress.snapshot.guidance;
    if (remembered?.temperature_step?.target != null && data.guidance?.temperature_step?.target == null) {
      return {...data, guidance: {...data.guidance, temperature_step: remembered.temperature_step,
        remote_setup: remembered.remote_setup}};
    }
    return data;
  }
  // Keep the instruction the user is answering, even after the ESP accepts its frame.
  return {...data, configuring: true, phase: remotePress.context.phase,
    event: remotePress.snapshot.event, guidance: remotePress.snapshot.guidance};
}

function setupInProgress(data) {
  return Boolean(data?.configuring || remotePress);
}

const prompts = {
  remote_choice: 'Bạn còn remote đang điều khiển được máy này không? Chọn Có để học tín hiệu, hoặc Không để thử bộ mã có sẵn theo hãng.',
  prepare: 'Đặt remote ở COOL, quạt AUTO, {start_temperature}°C rồi tắt máy bằng remote. Hướng remote vào đầu thu và bấm “Remote đã sẵn sàng”.',
  fan_choice: 'Đã thu chuỗi tăng và giảm nhiệt độ. Bạn có muốn học thêm các mức quạt?',
  learn_raw: 'Kiểm tra thao tác vừa bấm trên remote rồi xác nhận mẫu RAW hoặc chọn thu lại.',
  learn_retry: 'Đã hết thời gian chờ. Kiểm tra remote rồi tiếp tục học.',
  learn_reposition: 'Đã tạm dừng thu. Đưa remote về mức trước khi bấm rồi chọn “Bắt đầu thu lại”.',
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
  if (prompts[data.phase]) return prompts[data.phase].replaceAll('{start_temperature}', String(learningStartTemperature(data)));
  if (data.phase === 'discover_try' && event.code === 'DISCOVERY_CANDIDATE') {
    return event.message.replace(/Gõ discover try.*$/, 'Bấm “Phát thử ON” khi sẵn sàng.');
  }
  return event.message || '';
}

const stepNames = {
  remote_choice: 'Chọn cách thiết lập', prepare: 'Chuẩn bị remote', on: 'Học lệnh bật',
  temp_up_1: 'Tăng nhiệt độ lần 1', temp_up_2: 'Tăng nhiệt độ lần 2',
  temp_down_1: 'Giảm nhiệt độ lần 1', temp_down_2: 'Giảm nhiệt độ lần 2',
  fan_choice: 'Học tốc độ quạt', fan_low: 'Quạt thấp', fan_medium: 'Quạt vừa',
  fan_high: 'Quạt cao', fan_auto: 'Quạt tự động', off: 'Học lệnh tắt',
  discover_ready: 'Chuẩn bị thử mã', discover_try: 'Thử bộ mã', discover_feedback: 'Máy có bật không?',
  learn_raw: 'Xác nhận mẫu thu', learn_retry: 'Tiếp tục học', learn_reposition: 'Chuẩn bị thu lại',
  learn_save: 'Lưu hồ sơ', discover_save: 'Lưu hồ sơ'
};

const configurationGuides = {
  overview: {
    title: 'Hướng dẫn cấu hình',
    text: 'Chọn phần bạn cần hướng dẫn. Bạn có thể quay lại bước đang làm sau khi xem xong.'
  },
  wifi: {
    title: 'Kết nối ESP32 với Smart Room',
    text: '1. Cấp nguồn cho ESP32 đã nạp firmware SmartIR.\n2. Lấy địa chỉ IP của bo từ dòng [CHAT] hoặc danh sách thiết bị trên router.\n3. Mở Kết nối thiết bị, chọn ESP32-S3 thật, nhập địa chỉ có cổng :8080 và khóa API đã nạp.\n4. Bấm Kiểm tra và lưu kết nối.'
  },
  profile: {
    title: 'Tạo và chọn hồ sơ',
    text: '1. Khởi tạo vùng lưu nếu trang yêu cầu ở lần sử dụng đầu.\n2. Chọn ô Trống và hãng trên tem máy. Model là tùy chọn; chỉ tìm khi bạn biết mã.\n3. Đặt tên máy rồi bấm Bắt đầu thiết lập.\n4. Chọn Có nếu còn remote dùng được, hoặc Không nếu mất remote.\n5. Khi học hoặc thử xong, chọn hồ sơ để điều khiển.'
  },
  multi_brand: {
    title: 'Học nhiều hãng / Sóng mang IR',
    text: 'Cùng một quy trình học dùng cho nhiều hãng. Chọn hãng trên tem máy; nếu chưa biết, chọn Chưa biết hãng hoặc Hãng khác. Không cần đoán một model gần giống. Cần remote đang điều khiển được chính máy đó để làm nguồn học.\n\nChọn Có khi còn remote. Chuẩn bị COOL, quạt AUTO và mức bắt đầu {start_temperature}°C, rồi làm theo sáu mẫu chính: BẬT → tăng 1°C → tăng 1°C → giảm 1°C → giảm 1°C → TẮT. Có thể học thêm quạt khi web hỏi. Mỗi lần chỉ bấm đúng nút của bước hiện tại và chờ xác nhận mẫu.\n\nNếu giải mã được giao thức và trạng thái, đồng thời có bộ tạo lệnh phù hợp, hồ sơ dùng bộ mã của giao thức để tạo các lệnh hợp lệ. Tên hãng không bảo đảm mọi model dùng chung bộ mã. Nếu chưa giải mã được, chương trình yêu cầu đối chiếu trạng thái để xác nhận mẫu RAW. Khi chưa có bộ tạo lệnh phù hợp, RAW chỉ phát lại đúng tổ hợp nhiệt độ/quạt đã thu; không tự tạo đủ mọi nhiệt độ từ vài mẫu. Khung thiếu hoặc lỗi checksum cần thu lại.\n\nKY-022 thu chuỗi bao xung sau giải điều chế; nó không đo tần số sóng mang gốc. Với giao thức đã nhận dạng, sóng mang phát lấy theo cấu hình giao thức, không phải kết quả đo. Với RAW, giá trị Hz nhập là tham số để phát lại và cần được đối chiếu hoặc thử trên máy thật. Không ép mọi hãng dùng 38 kHz. Máy chỉ được xác nhận hoạt động khi bạn quan sát phản ứng thực tế.'
  },
  remote: {
    title: 'Có remote · Chuẩn bị để học',
    text: '1. Trên remote chọn COOL (bông tuyết), quạt AUTO và {start_temperature}°C.\n2. Bấm OFF riêng hoặc POWER để tắt, giữ các cài đặt vừa chọn.\n3. Trên web bấm Remote đã sẵn sàng.\n4. Chờ web hiện Học lệnh bật rồi bấm nút bật làm mát đúng một lần: COOL nếu có nút riêng, hoặc POWER/ON.\n5. Trên web chọn Đã bấm nút để kiểm tra. Sau đó làm theo chuỗi ON → tăng 1°C → tăng 1°C → giảm 1°C → giảm 1°C → quạt tùy chọn → OFF.\n\nDaikin ARC480A36 dùng COOL để bật và nút OFF riêng để tắt. ON/OFF nhỏ trong TIMER dùng hẹn giờ. Nút trên web là yêu cầu kiểm tra; khi hiện Tiếp tục học, bấm nút đó trên web trước khi thử remote lại.'
  },
  mispress: {
    title: 'Nếu lỡ bấm hai lần hoặc bấm sai',
    text: 'Bấm hai lần Đã bấm nút trên web chỉ là yêu cầu kiểm tra, không tạo thêm mẫu thu.\n\nRemote dùng chung POWER có thể bật rồi tắt nếu bấm hai lần; remote có nút OFF riêng dùng nút đó để tắt. Bạn dừng bấm, chọn Đã bấm nút để xem lần đầu đã thu được chưa. Nếu web đã chuyển bước thì làm theo bước mới.\n\nNếu vẫn ở Học lệnh bật: chuẩn bị lại COOL, quạt AUTO, {start_temperature}°C và trạng thái tắt; khi web chờ ON, bấm nút bật làm mát một lần. ARC480A36 dùng COOL để bật, không dùng ON trong TIMER.\n\nNếu đang ở bước nhiệt độ/quạt, đưa màn hình remote về đúng giá trị web yêu cầu. Khi hiện Tiếp tục học, bấm nút đó trên web trước khi thử remote lại. Các mẫu đã nhận vẫn được giữ.'
  },
  receiver: {
    title: 'Đặt remote và kiểm tra đầu thu',
    text: 'Hướng đầu phát của remote vào mắt thu KY-022, cách khoảng 0,5–1 m. Bấm ngắn từng lần, rồi chọn Đã bấm nút để kiểm tra kết quả. Chờ hướng dẫn tiếp theo trước khi bấm nút khác.\n\nVới mạch hiện tại, kiểm tra VCC KY-022 nối 3V3, OUT nối GPIO4 và GND nối chung. Nếu chưa nhận, thử thay góc hoặc khoảng cách rồi bấm lại đúng nút của bước đang chờ.'
  },
  discovery: {
    title: 'Mất remote · Thử bộ mã',
    text: '1. Chọn hãng trên tem máy. Không biết hoặc không thấy model thì giữ lựa chọn theo hãng.\n2. Cấp điện và để điều hòa đang tắt.\n3. Hướng LED phát vào mắt nhận rồi chọn Máy đang tắt.\n4. Bấm Phát thử ON một lần và quan sát máy.\n5. Chọn Máy đã bật để lưu, hoặc Máy chưa bật để xem ứng viên tiếp theo.\n6. Bấm Phát thử ON khi muốn thử ứng viên mới. Hết mẫu mà chưa được thì dừng và kiểm tra lại model hoặc bổ sung bộ mã.'
  },
  missing: {
    title: 'Thiếu model hoặc mất remote',
    text: 'Không biết model nhưng biết hãng: chọn hãng và bỏ qua model. Khi mất remote, mình thử lần lượt các bộ mã có sẵn của hãng; mỗi lần đều cần bạn quan sát máy và trả lời.\n\nKhông có hãng/model trong danh mục nhưng còn remote dùng được: chọn Hãng khác hoặc Chưa biết hãng rồi học trực tiếp. Nếu chưa giải mã được, mẫu RAW chỉ dùng lại các trạng thái đã thu.\n\nMất remote và chưa có bộ mã phù hợp: mình chưa thể tạo mã điều khiển mới chỉ từ tên máy. Bạn xem tem dàn lạnh để tìm đúng dòng, hoặc dùng remote mượn/thay thế đã điều khiển được máy để học. Remote thay thế chỉ được dùng làm nguồn học sau khi thử hoạt động trên máy.'
  },
  transmitter: {
    title: 'Hướng LED phát vào điều hòa',
    text: 'Đặt LED TSAL6200 hướng vào mắt nhận ở mặt trước dàn lạnh, thử gần khoảng 0,5–1 m và giữ đường truyền thoáng. Kiểm tra mạch transistor phát dùng GPIO5 và GND chung theo mạch đã lắp.\n\nChỉ chọn Máy đã bật sau khi quan sát máy thực sự bật, mở cánh gió hoặc chạy quạt.'
  },
  raw: {
    title: 'Xác nhận mẫu RAW',
    text: 'Mẫu này chưa giải mã được thành trạng thái. Đối chiếu màn hình remote với thao tác web đang yêu cầu. Chọn Xác nhận mẫu RAW khi đúng, hoặc Thu lại để bỏ mẫu này.\n\nHồ sơ RAW phát lại những tổ hợp đã thu. Nếu hồ sơ yêu cầu cấu hình sóng mang, điền giá trị phát trước khi thử.'
  }
};

function showConfigurationGuide(topic) {
  const displayed = learningDisplayData(current || {});
  const guidance = displayed.guidance;
  const content = configurationGuides[topic] || {
    title: stepNames[displayed.phase] || 'Thu lại tín hiệu',
    text: (topic === 'retry_power' ? guidance?.power_step?.retry : guidance?.temperature_step?.retry) || guideText(displayed)
  };
  $('profile-help-title').textContent = content.title;
  $('profile-help-text').textContent = content.text.replaceAll('{start_temperature}', String(learningStartTemperature(displayed)));
  $('profile-help').showModal();
}

function addStepRecovery(container, displayed) {
  const guidance = displayed.guidance || {};
  const power = guidance.power_step;
  const topic = guidance.temperature_step ? 'retry_step' : power ? 'retry_power' : null;
  if (!topic) return;
  const canPause = topic === 'retry_step' && displayed.learning_reposition_supported === true;
  if (canPause && (displayed.phase !== current.phase || displayed.phase === 'learn_reposition')) return;
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'secondary-button';
  button.dataset.stepRecovery = topic;
  button.textContent = canPause ? 'Chuẩn bị thu lại' : topic === 'retry_step' ? 'Remote đã ở mức cần thu?' :
    power.target === 'off' ? 'Remote đã tắt nhưng chưa thu?' : 'Remote đã bật nhưng chưa thu?';
  button.onclick = canPause ? () => {
    if (current.phase === displayed.phase) setup('learn_reposition');
  } : () => showConfigurationGuide(topic);
  container.append(button);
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

function renderRemoteSetup(card, displayed) {
  const panel = card.querySelector('.remote-setup');
  const setup = displayed.guidance?.remote_setup;
  panel.hidden = !setup;
  if (!setup) return;
  const title = document.createElement('strong');
  title.textContent = setup.title || (setup.before_temperature == null ? 'Trạng thái cần chuẩn bị trên remote' : `Mẫu cần thu: ${setup.temperature}°C`);
  const settings = document.createElement('div');
  settings.className = 'remote-settings';
  const temperatures = !Number.isFinite(setup.temperature) ? null : setup.before_temperature == null ? `${setup.temperature}°C` :
    `${setup.before_temperature}°C → ${setup.temperature}°C`;
  for (const value of [setup.mode, setup.fan ? `Quạt ${setup.fan}` : null, temperatures, setup.power].filter(Boolean)) {
    const chip = document.createElement('span');
    chip.textContent = value;
    settings.append(chip);
  }
  const path = document.createElement('p');
  path.className = 'remote-learning-path';
  path.textContent = 'Chu trình học: ' + setup.path;
  panel.replaceChildren(title, settings, ...(setup.path ? [path] : []));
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
  if (previous?.phase === 'discover_feedback' && (data.phase !== 'discover_feedback' || changedDevice)) {
    $('climate-notifications').querySelectorAll('.climate-toast a[href="#profile-actions"]')
      .forEach(link => link.closest('.climate-toast').remove());
  }
  if (remotePress && (!supportsProfiles(data) || data.config.device_url !== remotePress.deviceUrl ||
      (data.online && data.boot_id !== remotePress.context.boot_id))) {
    remotePress = null;
  }
  if (changedDevice || data.phase === 'learn_reposition') remotePress = null;
  if (remotePress?.feedback && data.event?.sequence !== remotePress.feedbackSequence) remotePress.feedback = '';
  if (!remotePress && data.online && supportsProfiles(data) && learningSteps.has(data.phase)) {
    remotePress = {context: {boot_id: data.boot_id, phase: data.phase, sequence: data.event?.sequence,
      capture_sequence: Number.isInteger(data.capture?.sequence) ? data.capture.sequence : 0},
      deviceUrl: data.config.device_url, snapshot: data, feedback: ''};
  }
  if (remotePress && data.press_feedback &&
      JSON.stringify(data.press_feedback_context) === JSON.stringify(remotePress.context)) remotePress.live = data.press_feedback;
  current = data;
  const displayed = learningDisplayData(data);
  const simulated = data.config.mode === 'simulation';
  const demo = data.config.demo === true;
  const state = data.state || {};
  const online = data.online;
  const smart = online && supportsProfiles(data);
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
  $('profile-picker').hidden = !smart || !data.storage_ready || displayed.configuring || !profilesReady;
  if (displayed.configuring) profileFormOpen = false;
  const creating = canChooseProfile && !setupInProgress(data) && profileFormOpen;
  $('profile-form').hidden = !creating;
  $('create-profile').hidden = !canChooseProfile && !setupInProgress(data);
  $('create-profile').textContent = setupInProgress(data) ? 'Tiếp tục học remote' :
    creating ? 'Đóng biểu mẫu' : 'Tạo hồ sơ';
  $('create-profile').setAttribute('aria-expanded', String(creating));
  const showRawCarrier = smart && !displayed.configuring && state.raw_needs_carrier;
  if (showRawCarrier && $('raw-form').hidden) $('learn-panel').open = true;
  $('raw-form').hidden = !showRawCarrier;
  if (smart && document.activeElement !== $('profile-select')) {
    $('profile-select').value = profileRows.some(row => row.slot === state.slot) ? String(state.slot) : '';
  }
  const phase = displayed.phase || 'idle';
  const panel = JSON.stringify([smart, data.storage_ready, phase, displayed.event, state.slot, profilesReady,
    data.configuring, data.capabilities, data.phase, data.learning_reposition_supported]);
  if (panel !== lastPanel) {
    lastPanel = panel;
    const event = data.event || {};
    let actions = [];
    let instruction = 'Kết nối ESP32 chạy SmartIR Multi-AC để thiết lập hồ sơ.';
    if (smart && !data.storage_ready) {
      instruction = 'Khởi tạo vùng lưu hồ sơ trên ESP32 trước khi thêm máy.';
      actions = [['init', 'Chuẩn bị vùng lưu hồ sơ']];
    } else if (smart && displayed.configuring) {
      instruction = guideText(displayed) || 'Làm theo bước hiện tại.';
      const stepActions = phaseButtons[phase] || [];
      actions = phase === 'learn_raw' && displayed.learning_reposition_supported === true && displayed.guidance?.temperature_step
        ? stepActions.filter(([action]) => action !== 'learn_reject') : [...stepActions];
      if (data.configuring) actions.push(['cancel_setup', 'Dừng thiết lập']);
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
    $('profile-actions').replaceChildren(...actions.map(([action, label]) => {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = phase === 'learn_reposition' && action === 'learn_retry' ? 'room-button' : 'secondary-button';
      button.textContent = label;
      button.onclick = event => {
        if (action === 'check_press') { if (event.detail > 1) return; return checkPress(); }
        if (action === 'init' && !confirm('Khởi tạo có thể xóa dữ liệu trong phân vùng FFat. Tiếp tục?')) return;
        setup(action);
      };
      return button;
    }));
    if (smart && !data.virtual_remote && displayed.configuring) addStepRecovery($('profile-actions'), displayed);
    if (data.virtual_remote && remotePress) {
      const virtual = document.createElement('button');
      virtual.type = 'button';
      virtual.className = 'secondary-button';
      virtual.dataset.virtualPress = '';
      virtual.textContent = 'Mô phỏng bấm nút remote';
      virtual.onclick = pressVirtualRemote;
      $('profile-actions').append(virtual);
    }
    renderRemoteSetup($('learn-panel'), displayed);
  }
  const feedback = remotePress?.feedback || data.press_feedback?.message || '';
  $('profile-feedback').textContent = previewText(feedback, data);
  $('profile-feedback').hidden = !feedback;
  const virtual = $('profile-actions').querySelector('[data-virtual-press]');
  if (virtual) virtual.hidden = Boolean(remotePress?.live?.received);
  updateBusy();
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
  try {
    const pressContext = remotePress ? {...remotePress.context} : null;
    const query = pressContext ? '?' + new URLSearchParams(pressContext) : '';
    const data = await api('/api/status' + query);
    if (busy || current !== prior) return;
    if (pressContext && JSON.stringify(pressContext) === JSON.stringify(remotePress?.context)) {
      data.press_feedback_context = pressContext;
      remotePress.live = data.press_feedback;
    } else delete data.press_feedback;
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
  if (!current?.virtual_remote || !remotePress || remotePress.live?.received) return;
  perform(async () => {
    const context = {...remotePress.context};
    const data = await api('/api/preview/press', context);
    data.press_feedback_context = context;
    remotePress.live = data.press_feedback;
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

function checkPress() {
  if (!remotePress) return;
  perform(async () => {
    const {status, result} = await api('/api/setup/check-press', remotePress.context);
    if (result.continue_ui) remotePress = null;
    else {
      remotePress.feedback = result.message;
      remotePress.feedbackSequence = status.event?.sequence;
    }
    render(status);
    if (result.continue_ui) {
      $('profile-feedback').textContent = previewText(result.message, status);
      $('profile-feedback').hidden = false;
      if (!status.configuring) await loadProfiles();
    }
  });
}

async function setup(action, fields = {}) {
  let focusActions = false;
  await perform(async () => {
    const data = await api('/api/setup', {action, boot_id: current.boot_id, sequence: current.event.sequence, ...fields});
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
    focusActions = ['setup_start', 'learn_reposition', 'learn_retry'].includes(action);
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
  if (create.hidden || create.disabled) {
    $('profiles-heading').focus({preventScroll: true});
  } else if (setupInProgress(current)) {
    ($('profile-actions').querySelector('button') || $('profiles-heading')).focus({preventScroll: true});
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
