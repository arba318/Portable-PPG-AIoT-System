import test from 'node:test';
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {devServer} from '../dev.js';
import {SimulatedESP32} from '../lib/simulator.js';

test('browser and simulated ESP32 trade HTTP commands and waveform snapshots', async t => {
  const operatorToken = 'test-operator';
  const deviceToken = 'test-device';
  let now = 1700000000000;
  const server = devServer({operatorToken, deviceToken, clock: () => now});
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  t.after(() => server.close());
  const url = `http://127.0.0.1:${server.address().port}`;
  const device = new SimulatedESP32(120);
  const get = (route, token = operatorToken, payload) => fetch(url + route, {
    method: payload ? 'POST' : 'GET',
    headers: {Authorization: `Bearer ${token}`, 'Content-Type': 'application/json'},
    body: payload ? JSON.stringify(payload) : undefined,
  });
  const sync = () => get('/api/device', deviceToken, device.snapshot(now));
  const view = async () => (await get('/api/operator')).json();

  const home = await fetch(url);
  assert.equal(home.status, 200);
  assert.match(await home.text(), /Infrared waveform/);
  assert.equal((await get('/api/operator', deviceToken)).status, 401);
  assert.equal((await get('/api/device', operatorToken, device.snapshot(now))).status, 401);
  assert.equal((await get('/api/device', deviceToken, {schema_version: 2})).status, 400);
  assert.equal((await get('/api/operator', operatorToken, {action: 'start'})).status, 409);
  assert.equal((await sync()).status, 204);
  const results = await Promise.all([1, 2].map(() => get('/api/operator', operatorToken, {action: 'start'})));
  assert.deepEqual(results.map(response => response.status).sort(), [202, 409]);
  assert.equal((await view()).command.action, 'start');

  const start = await sync();
  assert.equal(start.status, 200);
  device.apply(await start.text(), now);
  now += 2000;
  assert.equal((await sync()).status, 204);
  const active = await view();
  assert.equal(active.state.phase, 'capturing');
  assert.equal(active.state.waveform.length, 50);
  assert.ok(new Set(active.state.waveform).size > 30);
  assert.equal(active.last_command.status, 'applied');

  assert.equal((await get('/api/operator', operatorToken, {action: 'cancel', session_id: 1})).status, 202);
  device.apply(await (await sync()).text(), now);
  assert.equal((await sync()).status, 204);
  const canceled = await view();
  assert.equal(canceled.last_command.action, 'cancel');
  assert.equal(canceled.last_command.status, 'applied');
  assert.equal(canceled.state.phase, 'cancelled');
  assert.deepEqual(canceled.state.waveform, []);
  assert.equal(canceled.state.estimate, null);

  assert.equal((await get('/api/operator', operatorToken, {action: 'start'})).status, 202);
  device.apply(await (await sync()).text(), now);
  now += 10_100;
  await sync();
  assert.equal((await view()).state.phase, 'accepted');
  assert.equal((await view()).state.waveform.length, 250);
  now += 7_000;
  assert.equal((await view()).online, false);
  now += 300_000;
  assert.equal((await view()).state, null);
});
