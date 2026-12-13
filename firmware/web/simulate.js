import {startSimulator} from './lib/simulator.js';

const {PPG_SYNC_URL, PPG_DEVICE_TOKEN} = process.env;
if (!PPG_SYNC_URL || !PPG_DEVICE_TOKEN) {
  console.error('Set PPG_SYNC_URL and PPG_DEVICE_TOKEN.');
  process.exit(1);
}
const url = new URL(PPG_SYNC_URL);
if (!(url.protocol === 'https:' || (url.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(url.hostname)))) {
  console.error('Use HTTPS or a loopback URL.');
  process.exit(1);
}
const stop = startSimulator(url, PPG_DEVICE_TOKEN);
process.once('SIGINT', stop);
process.once('SIGTERM', stop);
