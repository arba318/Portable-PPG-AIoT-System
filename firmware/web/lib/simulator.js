import {randomInt} from 'node:crypto';

export class SimulatedESP32 {
  constructor(boot = randomInt(1, 0x100000000)) {
    this.boot = boot;
    this.session = 0;
    this.phase = 'idle';
    this.startedAt = 0;
    this.ack = 0;
    this.ackApplied = false;
    this.ackSession = 0;
  }

  snapshot(now) {
    let count = 0;
    if (this.phase === 'capturing') {
      count = Math.max(0, Math.min(1000, Math.floor((now - this.startedAt) / 10)));
      if (count === 1000) this.phase = 'accepted';
    } else if (this.phase === 'accepted') {
      count = 1000;
    }
    const waveform = Array.from({length: Math.ceil(count / 4)}, (_, index) => {
      const beat = (index * 1.2 / 25) % 1;
      const pulse = Math.exp(-((beat - .24) ** 2) / .016) + .27 * Math.exp(-((beat - .48) ** 2) / .010);
      return Math.round(58400 + 3250 * pulse + 120 * Math.sin(index / 13));
    });
    return {schema_version: 1, boot_id: this.boot, ack: this.ack,
      ack_applied: this.ackApplied, ack_session_id: this.ackSession,
      state: {session_id: this.session, phase: this.phase, source: 'simulated',
        quality: this.phase === 'accepted' ? 'accepted' : 'incomplete', sample_count: count,
        target_samples: 1000, waveform_hz: 25, waveform, estimate: null}};
  }

  apply(line, now) {
    const match = /^PPG1 (\d+) (\d+) (\d+) (start|cancel) (\d+)\n?$/.exec(line);
    if (!match) throw new Error('The backend returned an invalid firmware command.');
    const [, boot, sequence, expiry, action, session] = match;
    if (Number(boot) !== this.boot || Number(sequence) <= this.ack ||
        Number(expiry) * 1000 <= now) return;
    this.ack = Number(sequence);
    this.ackSession = Number(session);
    this.ackApplied = false;
    if (action === 'start' && this.phase !== 'capturing') {
      this.session = ((this.session + 1) >>> 0) || 1;
      this.startedAt = now;
      this.phase = 'capturing';
      this.ackSession = this.session;
      this.ackApplied = true;
    } else if (action === 'cancel' && this.phase === 'capturing' && this.session === Number(session)) {
      this.phase = 'cancelled';
      this.ackApplied = true;
    }
  }
}

export async function syncSimulator(url, token, device) {
  const response = await fetch(url, {
    method: 'POST',
    headers: {'Content-Type': 'application/json', Authorization: `Bearer ${token}`},
    body: JSON.stringify(device.snapshot(Date.now())),
    signal: AbortSignal.timeout(3000),
    redirect: 'error',
  });
  if (response.status === 200) device.apply(await response.text(), Date.now());
  else if (response.status !== 204) throw new Error(`Sync returned HTTP ${response.status}.`);
}

export function startSimulator(url, token, device = new SimulatedESP32()) {
  let stopped = false;
  let timer;
  let failure = '';
  async function tick() {
    try {
      await syncSimulator(url, token, device);
      failure = '';
    } catch (error) {
      if (error.message !== failure) console.error('Simulator:', error.message);
      failure = error.message;
    } finally {
      if (!stopped) timer = setTimeout(tick, 1500);
    }
  }
  tick();
  return () => {
    stopped = true;
    clearTimeout(timer);
  };
}
