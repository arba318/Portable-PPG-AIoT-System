import pg from 'pg';
import {createHandler} from './http.js';
import {PostgresStore} from './store.js';

let handler;

export async function cloud(request, route) {
  if (!handler) {
    const {DATABASE_URL, PPG_DEVICE_TOKEN, PPG_OPERATOR_TOKEN} = process.env;
    if (!DATABASE_URL || !PPG_DEVICE_TOKEN || !PPG_OPERATOR_TOKEN ||
        PPG_DEVICE_TOKEN === PPG_OPERATOR_TOKEN || Math.min(PPG_DEVICE_TOKEN.length, PPG_OPERATOR_TOKEN.length) < 24) {
      return Response.json({error: 'Dashboard backend is not configured.'}, {
        status: 503, headers: {'Cache-Control': 'no-store'},
      });
    }
    const pool = new pg.Pool({connectionString: DATABASE_URL, max: 2, connectionTimeoutMillis: 3000,
      idleTimeoutMillis: 5000, allowExitOnIdle: true});
    pool.on('error', error => console.error('Dashboard database pool:', error.code ?? error.name));
    handler = createHandler({store: new PostgresStore(pool), deviceToken: PPG_DEVICE_TOKEN,
      operatorToken: PPG_OPERATOR_TOKEN});
  }
  return handler(request, route);
}
