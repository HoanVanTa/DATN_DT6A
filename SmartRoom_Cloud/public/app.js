const element = id => document.getElementById(id);
const login = element('login');
const dashboard = element('dashboard');
const controls = element('control');
const notice = element('notice');
let sending = false;
let status = null;
let requestVersion = 0;
let timer;

async function request(body) {
  const response = await fetch('/api/room', body ? {
    method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body),
  } : { cache: 'no-store' });
  const data = await response.json();
  if (!response.ok) throw Object.assign(new Error(data.error || 'Yêu cầu chưa hoàn tất.'), { status: response.status });
  return data;
}

const commandStatus = {
  waiting: 'Đang chờ ESP32 lấy lệnh.',
  sent: 'ESP32 đã lấy lệnh, đang chờ xác nhận.',
  confirmed: 'ESP32 đã xác nhận phát hồng ngoại.',
  rejected: 'ESP32 từ chối lệnh. Kiểm tra hồ sơ và trạng thái điều hòa trên web local.',
  expired: 'Lệnh hết hạn trước khi ESP32 lấy lệnh.',
  unconfirmed: 'Chưa nhận xác nhận phát hồng ngoại. Kiểm tra điều hòa trước khi gửi lại.',
};

function render() {
  login.hidden = Boolean(status);
  dashboard.hidden = !status;
  element('logout').hidden = !status;
  if (!status) return;
  const { report, online, command, role, reportedAt } = status;
  controls.hidden = role !== 'operator';
  controls.disabled = sending || !online || !report || report.slot < 0 || report.configuring ||
    ['waiting', 'sent'].includes(command?.state);
  const connection = element('connection');
  connection.dataset.online = String(online);
  connection.textContent = online ? 'ESP32 trực tuyến' : 'ESP32 ngoại tuyến';
  element('count').textContent = report?.count ?? '—';
  element('radar').textContent = report?.radar == null ? '—' : report.radar ? 'Có người' : 'Không phát hiện';
  element('target').textContent = report?.target == null ? '—' : `${report.target} °C`;
  element('power').textContent = report?.power == null ? '—' : report.power ? 'Bật' : 'Tắt';
  element('updated').textContent = reportedAt ? `Dữ liệu nhận lúc ${new Date(reportedAt).toLocaleString('vi-VN')}` : 'Đang đợi ESP32 gửi dữ liệu.';
  element('profile').textContent = report?.profile || 'Chưa có hồ sơ điều hòa đang chạy.';
  element('auto-note').hidden = !report?.auto || role !== 'operator';
  element('result').textContent = commandStatus[command?.state] || 'Chưa có lệnh từ xa.';
  if (report && report.slot >= 0) {
    element('temp-input').min = Math.max(17, report.minimum);
    element('temp-input').max = Math.min(30, report.maximum);
  }
}

async function refresh() {
  clearTimeout(timer);
  const version = ++requestVersion;
  try {
    const next = await request();
    if (version !== requestVersion) return;
    status = next;
    notice.textContent = '';
  } catch (error) {
    if (version !== requestVersion) return;
    if (error.status === 401) {
      notice.textContent = '';
      status = null;
    } else {
      notice.textContent = error.message;
      if (status) status.online = false;
    }
  }
  render();
  timer = setTimeout(refresh, document.hidden ? 20000 : 5000);
}

element('login-form').addEventListener('submit', async event => {
  event.preventDefault();
  const form = event.currentTarget;
  const button = form.querySelector('button');
  button.disabled = true;
  try {
    await request({ action: 'login', ...Object.fromEntries(new FormData(form)) });
    form.elements.password.value = '';
    await refresh();
  } catch (error) {
    notice.textContent = error.message;
  } finally {
    button.disabled = false;
  }
});

element('logout').addEventListener('click', async () => {
  try {
    await request({ action: 'logout' });
    await refresh();
  } catch (error) {
    notice.textContent = error.message;
  }
});

async function send(action, value = 0) {
  if (controls.disabled) return;
  sending = true;
  render();
  try {
    await request({ action, value });
    await refresh();
  } catch (error) {
    await refresh();
    notice.textContent = error.message;
  } finally {
    sending = false;
    render();
  }
}

for (const button of controls.querySelectorAll('[data-action]')) {
  button.addEventListener('click', () => send(button.dataset.action));
}
for (const [id, action] of [['temperature', 'temp'], ['fan', 'fan']]) {
  element(id).addEventListener('submit', event => {
    event.preventDefault();
    send(action, Number(new FormData(event.currentTarget).get(action)));
  });
}
document.addEventListener('visibilitychange', () => { if (!document.hidden) refresh(); });
refresh();
