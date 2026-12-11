import assert from 'node:assert/strict';
import { test } from 'node:test';
import { createDeviceHandler, createRoomHandler } from '../lib/handlers.js';

const origin = 'https://smart-room.example';
const env = {
  SMARTROOM_OPERATOR_PASSWORD: 'operator-password-for-test',
  SMARTROOM_VIEWER_PASSWORD: 'viewer-password-for-test',
  SMARTROOM_SESSION_KEY: 'a-session-key-for-tests-at-least-32-chars',
  SMARTROOM_DEVICE_KEY: 'a-device-key-for-tests-at-least-32-chars',
};
const report = {
  boot: '617ba8c18ffbf127', slot: 1, generation: 2, profile: 'Điều hòa Smart Room',
  minimum: 17, maximum: 30, count: 2, radar: true, target: 27, power: true, fan: 1,
  auto: false, configuring: false,
};

function web(body, headers = {}) {
  return new Request(`${origin}/api/room`, body === undefined ? { headers } : {
    method: 'POST', headers: { Origin: origin, 'Content-Type': 'application/json', ...headers },
    body: JSON.stringify(body),
  });
}

function device(body, key = env.SMARTROOM_DEVICE_KEY) {
  return new Request(`${origin}/api/device`, { method: 'POST',
    headers: { Authorization: `Bearer ${key}`, 'Content-Type': 'application/json' },
    body: JSON.stringify(body) });
}

async function login(room, role) {
  const response = await room(web({ action: 'login', role,
    password: env[`SMARTROOM_${role.toUpperCase()}_PASSWORD`] }));
  assert.equal(response.status, 200);
  const token = response.headers.get('set-cookie');
  assert.match(token, /HttpOnly; SameSite=Strict;.*; Secure/);
  return { Cookie: token.split(';')[0] };
}

test('ESP32 telemetry can be viewed and only the operator can send a command', async () => {
  let state = {};
  const store = {
    loginAllowed: async () => true,
    async update(operation, input) {
      switch (operation) {
        case 'get': return state;
        case 'queue':
          state.command = { ...input, slot: 1, generation: 2, expiresAt: Date.now() + 50000, state: 'waiting' };
          return state;
        case 'device':
          state = { ...state, report: input.report, reportedAt: Date.now() };
          if (input.ack) state.command.state = input.ack.sent ? 'confirmed' : 'rejected';
          if (state.command?.state !== 'waiting') return {};
          state.command.state = 'sent';
          return { command: state.command };
      }
    },
  };
  const room = createRoomHandler(env, store);
  const board = createDeviceHandler(env, store);

  assert.equal((await room(web())).status, 401);
  assert.equal((await board(device({ report }, 'wrong'))).status, 401);
  assert.equal((await board(device({ report: { ...report, count: -1 } }))).status, 400);
  assert.equal((await board(device({ report }))).status, 204);
  const viewer = await login(room, 'viewer');
  const operator = await login(room, 'operator');
  const { online, report: measured } = await (await room(web(undefined, viewer))).json();
  assert.equal(online, true);
  assert.equal(measured.count, 2);
  assert.equal((await room(web({ action: 'off' }, viewer))).status, 403);
  assert.equal((await room(web({ action: 'off' }, { ...operator, Origin: 'https://foreign.example' }))).status, 403);
  assert.equal((await room(web({ action: 'temp', value: 31 }, operator))).status, 400);
  const queued = await room(web({ action: 'temp', value: 26 }, operator));
  assert.equal(queued.status, 202);
  const { command } = await queued.json();
  const handoff = await board(device({ report }));
  assert.equal(handoff.status, 200);
  assert.equal(await handoff.text(), `${command.id} temp 26 1 2 ${Math.floor(command.expiresAt / 1000)}`);
  assert.equal((await board(device({ report }))).status, 204);
  assert.equal((await board(device({ report: { ...report, target: 26 },
    ack: { id: command.id, code: 'sent', sent: true } }))).status, 204);
  const updated = await (await room(web(undefined, viewer))).json();
  assert.equal(updated.command.state, 'confirmed');
  assert.equal(updated.report.target, 26);
});

test('missing storage produces a clear configuration response', async () => {
  assert.equal((await createRoomHandler(env, null)(web())).status, 503);
  assert.equal((await createDeviceHandler(env, null)(device({ report }))).status, 503);
});
