import {createHash, timingSafeEqual} from 'node:crypto';
import {enqueue, readState, receive, RequestError} from './session.js';

const headers = {'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff'};

function authorized(request, token) {
  const value = request.headers.get('authorization') ?? '';
  if (!value.startsWith('Bearer ')) return false;
  const hash = input => createHash('sha256').update(input).digest();
  return timingSafeEqual(hash(value.slice(7)), hash(token));
}

async function body(request) {
  if (!request.headers.get('content-type')?.toLowerCase().startsWith('application/json')) {
    throw new RequestError(415, 'Send JSON for this request.');
  }
  if (!request.body) throw new RequestError(400, 'Send a JSON body.');
  const reader = request.body.getReader();
  const chunks = [];
  let bytes = 0;
  try {
    for (;;) {
      const result = await reader.read();
      if (result.done) break;
      bytes += result.value.length;
      if (bytes > 8192) {
        await reader.cancel();
        throw new RequestError(413, 'The request is too large.');
      }
      chunks.push(result.value);
    }
    try {
      return JSON.parse(Buffer.concat(chunks).toString('utf8'));
    } catch {
      throw new RequestError(400, 'The request body is invalid JSON.');
    }
  } finally {
    reader.releaseLock();
  }
}

export function createHandler({store, deviceToken, operatorToken, clock = Date.now}) {
  if (!deviceToken || !operatorToken || deviceToken === operatorToken) {
    throw new Error('Configure distinct device and operator tokens.');
  }
  return async function handle(request, route) {
    try {
      const device = route === 'device';
      const methods = device ? ['POST'] : ['GET', 'POST'];
      if (!methods.includes(request.method)) {
        return new Response(null, {status: 405, headers: {...headers, Allow: methods.join(', ')}});
      }
      if (!authorized(request, device ? deviceToken : operatorToken)) {
        throw new RequestError(401, device ? 'Invalid device credential.' : 'Invalid operator key.');
      }
      const incoming = request.method === 'POST' ? await body(request) : null;
      if (device) {
        const next = await store.update(state => receive(state, incoming, clock()));
        return next ? new Response(next, {headers: {...headers, 'Content-Type': 'text/plain; charset=utf-8'}})
          : new Response(null, {status: 204, headers});
      }
      if (request.method === 'POST') {
        const queued = await store.update(state => enqueue(state, incoming, clock()));
        return Response.json(queued, {status: 202, headers});
      }
      return Response.json(await store.update(state => readState(state, clock())), {headers});
    } catch (error) {
      if (error instanceof RequestError) return Response.json({error: error.message}, {status: error.status, headers});
      console.error('Dashboard backend error:', error.code ?? error.name);
      return Response.json({error: 'Dashboard service is temporarily unavailable.'}, {status: 503, headers});
    }
  };
}
