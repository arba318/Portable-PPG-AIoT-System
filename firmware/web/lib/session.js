export const STALE_MS = 7000;
const RETENTION_MS = 5 * 60_000;
const PHASES = ['idle', 'queued', 'capturing', 'accepted', 'rejected', 'cancelled'];
const ACTIVE = new Set(['queued', 'capturing']);
const UINT32 = 0xffffffff;

export class RequestError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

const uint = (value, max = UINT32) => Number.isInteger(value) && value >= 0 && value <= max;

export function validateSnapshot(body) {
  const invalid = () => { throw new RequestError(400, 'Invalid ESP32 snapshot.'); };
  if (!body || body.schema_version !== 1 || !uint(body.boot_id) || !body.boot_id ||
      !uint(body.ack) || !uint(body.ack_session_id) || typeof body.ack_applied !== 'boolean' ||
      (!body.ack && (body.ack_applied || body.ack_session_id))) invalid();
  const s = body.state;
  if (!s || !uint(s.session_id) || !PHASES.includes(s.phase) ||
      !['sensor', 'replay', 'simulated'].includes(s.source) || !/^[a-z_]{1,32}$/.test(s.quality ?? '') ||
      s.target_samples !== 1000 || s.waveform_hz !== 25 || !uint(s.sample_count, 1000) ||
      !Array.isArray(s.waveform) || s.waveform.length !== Math.ceil(s.sample_count / 4) ||
      !s.waveform.every(point => uint(point, 262143))) invalid();
  if ((s.phase === 'idle') !== (s.session_id === 0) ||
      (['idle', 'queued', 'cancelled'].includes(s.phase) && s.sample_count !== 0) ||
      (s.phase === 'accepted' && (s.sample_count !== 1000 || s.quality !== 'accepted'))) invalid();
  const estimate = s.estimate;
  if (estimate !== null && (!estimate || s.phase !== 'accepted' || s.source !== 'sensor' ||
      !Number.isFinite(estimate.sbp) || !Number.isFinite(estimate.dbp) ||
      estimate.sbp <= estimate.dbp || estimate.dbp <= 0)) invalid();
  return {
    boot_id: body.boot_id, ack: body.ack, ack_applied: body.ack_applied, ack_session_id: body.ack_session_id,
    state: {
      session_id: s.session_id, phase: s.phase, source: s.source, quality: s.quality,
      sample_count: s.sample_count, target_samples: s.target_samples, waveform_hz: s.waveform_hz,
      waveform: s.waveform, estimate: estimate === null ? null : {sbp: estimate.sbp, dbp: estimate.dbp},
    },
  };
}

export const newDevice = () => ({
  boot: 0, retired: [], sequence: 0, ack: 0, snapshot: null, seen: null, command: null, last: null,
});

export function maintain(device, now) {
  if (device.command && device.command.expiry * 1000 <= now) {
    device.last = {...device.command, status: 'expired'};
    device.command = null;
  }
  if (device.snapshot && now - device.seen >= RETENTION_MS) device.snapshot = null;
}

function canAdvance(before, after) {
  if (!before || before.phase === 'idle') return true;
  if (after.session_id !== before.session_id) {
    const delta = (after.session_id - before.session_id) >>> 0;
    return after.session_id !== 0 && delta < 0x80000000;
  }
  if (!ACTIVE.has(before.phase)) return before.phase === after.phase;
  if (after.phase === 'cancelled') return true;
  return after.phase !== 'idle' && !(before.phase === 'capturing' && after.phase === 'queued') &&
    after.sample_count >= before.sample_count;
}

export function receive(device, raw, now) {
  const message = validateSnapshot(raw);
  maintain(device, now);
  if (message.boot_id !== device.boot) {
    if (device.retired.includes(message.boot_id)) return null;
    if (device.boot) device.retired = [...device.retired, device.boot].slice(-32);
    if (device.command) device.last = {...device.command, status: 'device_restarted'};
    device.boot = message.boot_id;
    device.command = null;
    device.sequence = message.ack;
    device.ack = 0;
    device.snapshot = null;
    device.seen = null;
  }
  if (message.ack >= device.ack && canAdvance(device.snapshot, message.state)) {
    device.ack = message.ack;
    device.sequence = Math.max(device.sequence, message.ack);
    device.snapshot = message.state;
    device.seen = now;
    if (device.command && message.ack === device.command.sequence) {
      device.last = {...device.command, status: message.ack_applied ? 'applied' : 'declined',
        ack_session_id: message.ack_session_id};
      device.command = null;
    }
  }
  const c = device.command;
  return c ? `PPG1 ${device.boot} ${c.sequence} ${c.expiry} ${c.action} ${c.session_id}\n` : null;
}

export function enqueue(device, request, now) {
  maintain(device, now);
  if (!request || !['start', 'cancel'].includes(request.action) ||
      (request.action === 'cancel' && (!uint(request.session_id) || !request.session_id))) {
    throw new RequestError(400, 'Specify Start or a valid session to cancel.');
  }
  if (!device.snapshot || now - device.seen >= STALE_MS) throw new RequestError(409, 'The ESP32 is offline.');
  if (device.command) throw new RequestError(409, 'Waiting for the ESP32 to acknowledge the previous command.');
  const active = ACTIVE.has(device.snapshot.phase);
  if (request.action === 'start' && active) throw new RequestError(409, 'A capture is already active.');
  if (request.action === 'cancel' && (!active || request.session_id !== device.snapshot.session_id)) {
    throw new RequestError(409, 'The session you tried to cancel is no longer active.');
  }
  if (device.sequence === UINT32) throw new RequestError(409, 'Restart the ESP32 to reset its command sequence.');
  device.command = {action: request.action, sequence: ++device.sequence,
    session_id: request.action === 'start' ? 0 : request.session_id,
    expiry: Math.floor(now / 1000) + 15, status: 'pending'};
  return device.command;
}

export function readState(device, now) {
  maintain(device, now);
  return {online: Boolean(device.snapshot && now - device.seen < STALE_MS), boot_id: device.boot,
    last_seen: device.seen, state: device.snapshot, command: device.command, last_command: device.last};
}
