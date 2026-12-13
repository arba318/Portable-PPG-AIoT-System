import {randomBytes} from 'node:crypto';
import {readFile} from 'node:fs/promises';
import {createServer} from 'node:http';
import {pathToFileURL} from 'node:url';
import {Readable} from 'node:stream';
import {createHandler} from './lib/http.js';
import {MemoryStore} from './lib/store.js';
import {startSimulator} from './lib/simulator.js';

const files = new Map([
  ['/', ['index.html', 'text/html']],
  ['/app.js', ['app.js', 'text/javascript']],
  ['/style.css', ['style.css', 'text/css']],
]);
const config = JSON.parse(await readFile(new URL('./vercel.json', import.meta.url), 'utf8'));

export function devServer({operatorToken, deviceToken, store = new MemoryStore(), clock}) {
  const handle = createHandler({store, operatorToken, deviceToken, clock});
  return createServer(async (incoming, outgoing) => {
    try {
      for (const header of config.headers[0].headers) outgoing.setHeader(header.key, header.value);
      const path = new URL(incoming.url, 'http://localhost').pathname;
      if (path === '/api/operator' || path === '/api/device') {
        const options = {method: incoming.method, headers: incoming.headers};
        if (!['GET', 'HEAD'].includes(incoming.method)) {
          options.body = Readable.toWeb(incoming);
          options.duplex = 'half';
        }
        const response = await handle(new Request(`http://localhost${path}`, options), path.slice(5));
        outgoing.writeHead(response.status, Object.fromEntries(response.headers));
        outgoing.end(response.body ? Buffer.from(await response.arrayBuffer()) : undefined);
      } else if (incoming.method === 'GET' && files.has(path)) {
        const [name, mime] = files.get(path);
        const content = await readFile(new URL(`./public/${name}`, import.meta.url));
        outgoing.writeHead(200, {'Content-Type': `${mime}; charset=utf-8`, 'Cache-Control': 'no-store'});
        outgoing.end(content);
      } else {
        outgoing.writeHead(404);
        outgoing.end('Page not found.');
      }
    } catch (error) {
      console.error('Local dashboard:', error.message);
      if (!outgoing.headersSent) outgoing.writeHead(500);
      outgoing.end();
    }
  });
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const operatorToken = process.env.PPG_OPERATOR_TOKEN || randomBytes(18).toString('base64url');
  const deviceToken = process.env.PPG_DEVICE_TOKEN || randomBytes(24).toString('base64url');
  const port = Number(process.env.PORT ?? 3100);
  const server = devServer({operatorToken, deviceToken});
  server.listen(port, '127.0.0.1', () => {
    const url = `http://127.0.0.1:${server.address().port}`;
    console.log(`Dashboard: ${url}\nOperator key: ${operatorToken}`);
    const stop = process.env.PPG_SIMULATOR === 'off' ? () => {} : startSimulator(`${url}/api/device`, deviceToken);
    process.once('SIGINT', () => { stop(); server.close(); });
    process.once('SIGTERM', () => { stop(); server.close(); });
  });
}
