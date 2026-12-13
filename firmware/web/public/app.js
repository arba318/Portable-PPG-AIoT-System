const $ = id => document.getElementById(id);
const canvas = $('wave');
const ctx = canvas.getContext('2d');
const activePhases = new Set(['queued', 'capturing']);
const phaseLabels = {idle:'Idle', queued:'Queued', capturing:'Capturing', accepted:'Accepted',
  rejected:'Rejected', cancelled:'Cancelled'};
let key = '', latest = null, generation = 0, timer, submitting = false, online = false, connectionError = false;

function set(id, value) {
  if ($(id).textContent !== value) $(id).textContent = value;
}

function notice(message = '') {
  set('notice', message);
  $('notice').hidden = !message;
}

function draw() {
  const {width, height} = canvas.getBoundingClientRect();
  if (!width || !height) return;
  const ratio = Math.min(devicePixelRatio || 1, 3);
  canvas.width = Math.round(width * ratio);
  canvas.height = Math.round(height * ratio);
  ctx.scale(ratio, ratio);
  ctx.strokeStyle = '#213741';
  ctx.beginPath();
  for (let i = 1; i < 10; i++) {
    ctx.moveTo(width * i / 10, 0);
    ctx.lineTo(width * i / 10, height);
  }
  for (let i = 1; i < 5; i++) {
    ctx.moveTo(0, height * i / 5);
    ctx.lineTo(width, height * i / 5);
  }
  ctx.stroke();
  const points = latest?.state?.waveform ?? [];
  canvas.dataset.points = String(points.length);
  if (points.length < 2) return;
  const low = Math.min(...points);
  const range = Math.max(800, Math.max(...points) - low);
  ctx.strokeStyle = online ? '#91e4ce' : '#aac1c8';
  ctx.lineWidth = 2;
  ctx.beginPath();
  points.forEach((point, i) => {
    const x = i * width / 250;
    const y = height * (.88 - .76 * (point - low) / range);
    if (i) ctx.lineTo(x, y);
    else ctx.moveTo(x, y);
  });
  ctx.stroke();
}

function render() {
  const s = latest?.state;
  const phase = s?.phase ?? 'idle';
  const active = activePhases.has(phase);
  const pending = latest?.command;
  const last = latest?.last_command;
  const points = s?.waveform?.length ?? 0;
  online = Boolean(latest?.online && !connectionError);
  $('link').dataset.online = String(online);
  set('link', online ? 'Device online' : key ? 'Device offline' : 'Operator locked');
  $('access').hidden = Boolean(key);
  $('disconnect').hidden = !key;
  set('source', s?.source === 'simulated' || s?.source === 'replay'
    ? 'Simulated ESP32 data' : s ? 'ESP32 sensor data' : 'Waiting for device telemetry');
  set('context', s?.source === 'simulated' || s?.source === 'replay'
    ? 'Using simulated data to verify the remote capture controls.'
    : 'Connect to view the device’s infrared signal and control a capture.');
  set('phase', phaseLabels[phase]);
  set('session-id', s?.session_id ? `#${s.session_id}` : '—');
  set('quality', phase === 'rejected' ? s.quality.replaceAll('_', ' ') :
    phase === 'accepted' ? 'Accepted' : active ? 'Capture in progress' :
      phase === 'cancelled' ? 'Capture cancelled' : 'Awaiting capture');
  set('estimate', online && s?.estimate ? `${s.estimate.sbp} / ${s.estimate.dbp} mmHg` : '—');
  set('seen', latest?.last_seen ? new Date(latest.last_seen).toLocaleTimeString() : '—');
  set('sample-count', `${(s?.sample_count ?? 0).toLocaleString('en-US')} / 1,000 samples`);
  $('progress').value = s?.sample_count ?? 0;
  $('empty').hidden = points >= 2;
  set('empty', phase === 'cancelled' ? 'Capture cancelled.' :
    active ? 'Waiting for the first samples…' : 'The waveform appears during capture.');
  canvas.setAttribute('aria-label', `Infrared PPG waveform, ${points} points${!online && points ? ', last known signal' : ''}.`);
  $('start').disabled = !online || active || Boolean(pending) || submitting;
  $('cancel').disabled = !online || !active || Boolean(pending) || submitting;
  const actions = {applied:'acknowledged', declined:'declined', expired:'expired',
    device_restarted:'cleared after device restart'};
  set('command', !key ? 'Connect to send commands.' : submitting ? 'Sending command…' :
    pending ? `Waiting for ESP32 to acknowledge ${pending.action}…` :
      last ? `${last.action === 'start' ? 'Start' : 'Cancel'} ${actions[last.status]}.` :
        online ? 'Ready for a command.' : 'Waiting for the ESP32 to connect.');
  draw();
}

async function request(token, payload) {
  const options = {headers: {Authorization: `Bearer ${token}`}, cache:'no-store',
    signal: AbortSignal.timeout(5000)};
  if (payload) {
    options.method = 'POST';
    options.headers['Content-Type'] = 'application/json';
    options.body = JSON.stringify(payload);
  }
  const response = await fetch('/api/operator', options);
  const body = await response.json();
  if (!response.ok) throw Object.assign(new Error(body.error), {status: response.status});
  return body;
}

function disconnect() {
  generation++;
  clearTimeout(timer);
  key = '';
  latest = null;
  submitting = false;
  connectionError = false;
  notice();
  render();
}

async function poll(epoch) {
  try {
    const snapshot = await request(key);
    if (epoch !== generation) return;
    latest = snapshot;
    if (connectionError) notice();
    connectionError = false;
  } catch (error) {
    if (epoch !== generation) return;
    if (error.status === 401) {
      disconnect();
      notice('The operator key changed. Connect again.');
      return;
    }
    connectionError = true;
    notice('Connection interrupted. Retrying the dashboard API.');
  }
  render();
  timer = setTimeout(() => poll(epoch), 850);
}

$('access').addEventListener('submit', async event => {
  event.preventDefault();
  const button = $('connect');
  button.disabled = true;
  notice();
  const token = $('key').value.trim();
  try {
    latest = await request(token);
    key = token;
    $('key').value = '';
    render();
    $('disconnect').focus();
    const epoch = ++generation;
    timer = setTimeout(() => poll(epoch), 850);
  } catch (error) {
    notice(error.status ? error.message : 'Could not connect to the dashboard API.');
  } finally {
    button.disabled = false;
  }
});

async function send(action) {
  const epoch = ++generation;
  clearTimeout(timer);
  submitting = true;
  notice();
  render();
  try {
    const result = await request(key, {action, session_id: latest?.state?.session_id ?? 0});
    if (epoch === generation) latest.command = result;
  } catch (error) {
    if (epoch === generation) notice(error.status ? error.message : 'Could not submit the command.');
  } finally {
    if (epoch === generation) {
      submitting = false;
      render();
      poll(epoch);
    }
  }
}

$('start').addEventListener('click', () => send('start'));
$('cancel').addEventListener('click', () => send('cancel'));
$('disconnect').addEventListener('click', () => { disconnect(); $('key').focus(); });
new ResizeObserver(draw).observe(canvas);
render();
