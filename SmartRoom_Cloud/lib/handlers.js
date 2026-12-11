import { createHash, createHmac, randomUUID, timingSafeEqual } from 'node:crypto';
import { createStore } from './store.js';

const sessionAge = 8 * 3600;
const idPattern = /^[a-f0-9]{32}$/;
const message = (error, status) => json({ error }, status);

function json(body, status = 200, headers = {}) {
  return Response.json(body, { status, headers: { 'Cache-Control': 'no-store', ...headers } });
}

function sameSecret(value, secret) {
  if (typeof value !== 'string' || typeof secret !== 'string') return false;
  const digest = text => createHash('sha256').update(text).digest();
  return timingSafeEqual(digest(value), digest(secret));
}

function passwords(env) {
  return { operator: env.SMARTROOM_OPERATOR_PASSWORD, viewer: env.SMARTROOM_VIEWER_PASSWORD };
}

function signature(body, password, key) {
  return createHmac('sha256', key).update(body).update('\0').update(password).digest('base64url');
}

function sessionRole(request, keys, key) {
  const token = request.headers.get('cookie')?.match(/(?:^|; *)smartroom_cloud=([^;]+)/)?.[1];
  const parsed = token?.match(/^(operator|viewer)\.(\d{10})\.([A-Za-z0-9_-]{43})$/);
  if (!parsed) return null;
  const [, role, expires, signed] = parsed;
  if (!keys[role] || Number(expires) <= Date.now() / 1000) return null;
  return sameSecret(signed, signature(`${role}.${expires}`, keys[role], key)) ? role : null;
}

function cookie(value, age, secure) {
  return `smartroom_cloud=${value}; Path=/; HttpOnly; SameSite=Strict; Max-Age=${age}${secure ? '; Secure' : ''}`;
}

async function readJson(request) {
  const limit = 2048;
  if (request.headers.get('content-type')?.split(';')[0].trim() !== 'application/json') return null;
  if (Number(request.headers.get('content-length')) > limit || !request.body) return null;
  const reader = request.body.getReader();
  let size = 0;
  const chunks = [];
  for (;;) {
    const { value, done } = await reader.read();
    if (done) break;
    size += value.length;
    if (size > limit) {
      await reader.cancel();
      return null;
    }
    chunks.push(value);
  }
  try {
    const body = JSON.parse(Buffer.concat(chunks).toString('utf8'));
    return body && typeof body === 'object' && !Array.isArray(body) ? body : null;
  } catch {
    return null;
  }
}

function makeCommand(body) {
  const { action, value = 0 } = body;
  if ((action === 'on' || action === 'off') && value === 0 ||
      action === 'temp' && integer(value, 17, 30) ||
      action === 'fan' && integer(value, 0, 3)) {
    return { id: randomUUID().replaceAll('-', ''), action, value };
  }
  return null;
}

const queueErrors = {
  offline: 'ESP32 đang ngoại tuyến.',
  unavailable: 'Chọn hồ sơ điều hòa trên web local và hoàn tất quá trình thiết lập.',
  busy: 'Đang chờ kết quả lệnh trước.',
  temperature: 'Mức nhiệt nằm ngoài khoảng của hồ sơ điều hòa.',
};

export function createRoomHandler(env = process.env, store = createStore(env)) {
  return async request => {
    const keys = passwords(env);
    const sessionKey = env.SMARTROOM_SESSION_KEY;
    if (!store || !keys.operator || keys.operator.length < 16 || sessionKey?.length < 32 || !sessionKey ||
        (keys.viewer && (keys.viewer.length < 16 || keys.viewer === keys.operator))) {
      return message('Cấu hình lưu trữ hoặc tài khoản Smart Room chưa hoàn tất.', 503);
    }
    const role = sessionRole(request, keys, sessionKey);
    const url = new URL(request.url);
    const secure = env.VERCEL === '1' || url.protocol === 'https:';
    try {
      if (request.method === 'GET') {
        if (!role) return message('Vui lòng đăng nhập Smart Room.', 401);
        const state = await store.update('get');
        return json({ role, report: state.report || null, reportedAt: state.reportedAt || null,
          online: Boolean(state.reportedAt && Date.now() - state.reportedAt <= 40000),
          command: state.command || null });
      }
      if (request.method !== 'POST') return message('Phương thức không hợp lệ.', 405);
      if (request.headers.get('origin') !== url.origin) return message('Nguồn gửi yêu cầu không hợp lệ.', 403);
      const body = await readJson(request);
      if (!body) return message('Yêu cầu không hợp lệ.', 400);
      if (body.action === 'login') {
        const address = request.headers.get('x-vercel-forwarded-for') || 'local';
        const rateKey = createHash('sha256').update(address).digest('hex').slice(0, 32);
        if (!await store.loginAllowed(rateKey)) return message('Thử lại sau một phút.', 429);
        if (!Object.hasOwn(keys, body.role) || !sameSecret(body.password, keys[body.role])) {
          return message('Mật khẩu hoặc quyền truy cập không hợp lệ.', 401);
        }
        const expires = Math.floor(Date.now() / 1000) + sessionAge;
        const value = `${body.role}.${expires}`;
        const signed = `${value}.${signature(value, keys[body.role], sessionKey)}`;
        return json({ role: body.role }, 200, { 'Set-Cookie': cookie(signed, sessionAge, secure) });
      }
      if (body.action === 'logout') return json({}, 200, { 'Set-Cookie': cookie('', 0, secure) });
      if (!role) return message('Vui lòng đăng nhập Smart Room.', 401);
      if (role !== 'operator') return message('Tài khoản này chỉ có quyền xem.', 403);
      const command = makeCommand(body);
      if (!command) return message('Lệnh điều hòa không hợp lệ.', 400);
      const result = await store.update('queue', command);
      if (result.error) return message(queueErrors[result.error], 409);
      return json({ command: result.command }, 202);
    } catch {
      return message('Tạm thời chưa kết nối được kho dữ liệu.', 503);
    }
  };
}

const integer = (value, minimum, maximum) => Number.isInteger(value) && value >= minimum && value <= maximum;
const nullable = (value, valid) => value === null || valid(value);
const boolean = value => typeof value === 'boolean';
const setpoint = value => typeof value === 'number' && value >= 16 && value <= 32;

function validReport(report) {
  return report && typeof report.boot === 'string' && /^[a-f0-9]{16}$/.test(report.boot) &&
    integer(report.slot, -1, 7) && integer(report.generation, 0, 0xffffffff) &&
    typeof report.profile === 'string' && report.profile.length <= 48 &&
    integer(report.minimum, 16, 32) && integer(report.maximum, report.minimum, 32) &&
    nullable(report.count, value => integer(value, 0, 10000)) &&
    nullable(report.power, boolean) && nullable(report.radar, boolean) && nullable(report.target, setpoint) &&
    nullable(report.fan, value => integer(value, 0, 3)) &&
    boolean(report.auto) && boolean(report.configuring);
}

function validAck(ack) {
  return ack && typeof ack.id === 'string' && idPattern.test(ack.id) && boolean(ack.sent) &&
    typeof ack.code === 'string' && /^[A-Za-z0-9_]{1,48}$/.test(ack.code);
}

export function createDeviceHandler(env = process.env, store = createStore(env)) {
  return async request => {
    const key = env.SMARTROOM_DEVICE_KEY;
    if (!store || !key || key.length < 32) return message('Thiết bị chưa được cấu hình.', 503);
    if (request.method !== 'POST') return message('Phương thức không hợp lệ.', 405);
    if (!sameSecret(request.headers.get('authorization'), `Bearer ${key}`)) {
      return message('Khóa ESP32 không hợp lệ.', 401);
    }
    try {
      const body = await readJson(request);
      if (!validReport(body?.report) || (body.ack !== undefined && !validAck(body.ack))) {
        return message('Gói dữ liệu ESP32 không hợp lệ.', 400);
      }
      const { command } = await store.update('device', { report: body.report, ack: body.ack });
      if (!command) return new Response(null, { status: 204, headers: { 'Cache-Control': 'no-store' } });
      const line = [command.id, command.action, command.value, command.slot, command.generation,
        Math.floor(command.expiresAt / 1000)].join(' ');
      return new Response(line, { headers: { 'Content-Type': 'text/plain', 'Cache-Control': 'no-store' } });
    } catch {
      return message('Tạm thời chưa kết nối được kho dữ liệu.', 503);
    }
  };
}
