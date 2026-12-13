CREATE TABLE IF NOT EXISTS ppg_device_state (
    id integer PRIMARY KEY CHECK (id = 1),
    state jsonb NOT NULL CHECK (jsonb_typeof(state) = 'object')
);
