import test from 'node:test';
import assert from 'node:assert/strict';
import {newDevice, receive, enqueue, readState} from '../lib/session.js';
import {SimulatedESP32} from '../lib/simulator.js';

test('starts, advances and cancels using firmware-format acknowledgements', () => {
  const model = newDevice();
  const device = new SimulatedESP32(15);
  const now = 1700000000000;
  assert.equal(receive(model, device.snapshot(now), now), null);
  enqueue(model, {action:'start'}, now);
  const start = receive(model, device.snapshot(now), now);
  assert.match(start, /^PPG1 15 1 \d+ start 0\n$/);
  assert.equal(receive(model, device.snapshot(now), now), start);
  device.apply(start, now);
  receive(model, device.snapshot(now + 2000), now + 2000);
  const state = readState(model, now + 2000);
  assert.equal(state.state.phase, 'capturing');
  assert.equal(state.state.waveform.length, 50);
  assert.equal(state.last_command.status, 'applied');
  assert.throws(() => enqueue(model, {action:'cancel', session_id:2}, now + 2000), /session/i);
  enqueue(model, {action:'cancel', session_id:1}, now + 2000);
  device.apply(receive(model, device.snapshot(now + 2000), now + 2000), now + 2000);
  receive(model, device.snapshot(now + 2200), now + 2200);
  assert.equal(readState(model, now + 2200).state.phase, 'cancelled');
  assert.deepEqual(readState(model, now + 2200).state.waveform, []);
  assert.equal(readState(model, now + 10000).online, false);
});

test('expires queued commands and invalidates them when the device boots again', () => {
  const model = newDevice();
  const now = 1700000000000;
  const one = new SimulatedESP32(101);
  receive(model, one.snapshot(now), now);
  enqueue(model, {action:'start'}, now);
  receive(model, one.snapshot(now + 20000), now + 20000);
  assert.equal(readState(model, now + 20000).last_command.status, 'expired');
  enqueue(model, {action:'start'}, now + 20000);
  receive(model, new SimulatedESP32(102).snapshot(now + 20100), now + 20100);
  assert.equal(readState(model, now + 20100).last_command.status, 'device_restarted');
  assert.equal(receive(model, one.snapshot(now + 20200), now + 20200), null);
  assert.equal(readState(model, now + 20200).boot_id, 102);
});
