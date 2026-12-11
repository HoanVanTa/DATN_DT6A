const storageKey = 'smart-room:v1:device';

// All state transitions use one atomic operation, including a command being
// issued and the ESP32 taking it. A lost response never triggers an IR retry.
const updateState = `
local state = cjson.decode(redis.call('GET', KEYS[1]) or '{}')
local operation, now = ARGV[1], tonumber(ARGV[2])
local input = cjson.decode(ARGV[3])
local command = state.command
local changed = false
local online = state.report and now - state.reportedAt <= 40000

if command and command.expiresAt <= now then
  if command.state == 'waiting' then
    command.state, changed = 'expired', true
  elseif command.state == 'sent' then
    command.state, changed = 'unconfirmed', true
  end
end

local result
if operation == 'queue' then
  if not online then return '{"error":"offline"}' end
  if state.report.slot < 0 or state.report.configuring then return '{"error":"unavailable"}' end
  if command and (command.state == 'waiting' or command.state == 'sent') then
    return '{"error":"busy"}'
  end
  if input.action == 'temp' and
      (input.value < state.report.minimum or input.value > state.report.maximum) then
    return '{"error":"temperature"}'
  end
  input.state, input.expiresAt = 'waiting', now + 50000
  input.boot, input.slot, input.generation = state.report.boot, state.report.slot, state.report.generation
  state.command, changed = input, true
elseif operation == 'device' then
  local report, ack = input.report, input.ack
  if ack and command and command.id == ack.id and command.boot == report.boot and
      (command.state == 'sent' or command.state == 'unconfirmed') then
    command.state = ack.sent and 'confirmed' or 'rejected'
    command.code = ack.code
  end
  state.report, state.reportedAt, changed = report, now, true
  if command and command.state == 'waiting' then
    if command.boot ~= report.boot or command.slot ~= report.slot or
        command.generation ~= report.generation or report.configuring then
      command.state, command.code = 'rejected', 'profile_changed'
    else
      command.state, result = 'sent', command
    end
  end
end

if changed then redis.call('SET', KEYS[1], cjson.encode(state), 'EX', 86400) end
if operation == 'device' then return cjson.encode({ command = result }) end
return cjson.encode(state)
`;

export function createStore(env = process.env, request = fetch) {
  const url = env.KV_REST_API_URL || env.UPSTASH_REDIS_REST_URL;
  const token = env.KV_REST_API_TOKEN || env.UPSTASH_REDIS_REST_TOKEN;
  if (!url?.startsWith('https://') || !token) return null;

  async function redis(args) {
    const response = await request(url, {
      method: 'POST',
      headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'application/json' },
      body: JSON.stringify(args),
      signal: AbortSignal.timeout(5000),
    });
    if (!response.ok) throw new Error('Redis request failed');
    const data = await response.json();
    if (data.error) throw new Error('Redis command failed');
    return data.result;
  }

  return {
    async update(operation, input = {}, now = Date.now()) {
      return JSON.parse(await redis(['EVAL', updateState, '1', storageKey,
        operation, String(now), JSON.stringify(input)]));
    },
    async loginAllowed(id) {
      const script = 'local n = redis.call("INCR", KEYS[1]); if n == 1 then redis.call("EXPIRE", KEYS[1], 60) end; return n';
      return await redis(['EVAL', script, '1', `smart-room:v1:login:${id}`]) <= 8;
    },
  };
}
