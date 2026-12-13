import {newDevice} from './session.js';

export class MemoryStore {
  #state = newDevice();

  async update(operation) {
    const candidate = structuredClone(this.#state);
    const result = operation(candidate);
    this.#state = candidate;
    return result;
  }
}

export class PostgresStore {
  constructor(pool) {
    this.pool = pool;
  }

  async update(operation) {
    const client = await this.pool.connect();
    try {
      await client.query('BEGIN');
      await client.query(
        'INSERT INTO ppg_device_state (id, state) VALUES (1, $1) ON CONFLICT (id) DO NOTHING',
        [newDevice()],
      );
      const {rows: [row]} = await client.query('SELECT state FROM ppg_device_state WHERE id = 1 FOR UPDATE');
      const before = JSON.stringify(row.state);
      const result = operation(row.state);
      if (before !== JSON.stringify(row.state)) {
        await client.query('UPDATE ppg_device_state SET state = $1 WHERE id = 1', [row.state]);
      }
      await client.query('COMMIT');
      return result;
    } catch (error) {
      await client.query('ROLLBACK').catch(() => {});
      throw error;
    } finally {
      client.release();
    }
  }
}
