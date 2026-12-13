# Portable PPG remote console

This dashboard talks to a single ESP32 or simulator over the [device sync contract](../DEVICE_SYNC.md). The browser submits requests and waits for device acknowledgements. The device owns the session state. Simulated captures are labeled and leave the experimental pressure value blank.

## Run locally with the simulator

From the project root:

```sh
cd firmware/web
npm run dev
```

Open the loopback URL printed in the terminal and enter the generated operator key. Start a capture and wait for the waveform to advance. Cancel during the 10-second window and check that the browser shows **Cancel acknowledged** and clears the waveform. Let a second capture finish to see the full 250-point waveform. Press Ctrl+C to stop the server and simulator. The local server uses in-memory state and resets when stopped.

Run `npm test` from this directory. The HTTP tests use a loopback server with the same request handlers as the Vercel functions.

## Configure Vercel later

Use `firmware/web` as the Vercel project root and the Other framework preset. The Vercel configuration serves `public/` and uses Node.js functions from `api/`. Use Node.js 24.x for the Vercel project. [Vercel Node.js runtime](https://vercel.com/docs/functions/runtimes/node-js)

Provision a PostgreSQL database and execute [the schema](sql/schema.sql) against it. Set these variables in the deployment environment:

| Variable | Value |
| --- | --- |
| `DATABASE_URL` | PostgreSQL connection string from the provider. Use its TLS configuration and a pooled URL when available. |
| `PPG_OPERATOR_TOKEN` | Random operator key, at least 24 characters. Enter this key in the dashboard. |
| `PPG_DEVICE_TOKEN` | A different random secret, at least 24 characters. Give it only to the simulated or physical ESP32. |

The simulator can run from your workstation against an authorized deployment. Set `PPG_SYNC_URL` to the full HTTPS URL ending in `/api/device`, set `PPG_DEVICE_TOKEN`, and run `npm run simulate`. Stop the simulator before connecting the physical ESP32 to that device endpoint. If you enable deployment-level access controls, the ESP32 must still be able to reach its HTTPS sync endpoint using the firmware credential and without a redirect.

The service stores one device snapshot and one pending command in PostgreSQL. The browser sees a stale connection after seven seconds without a valid sync. A snapshot older than five minutes is cleared on the next request. The backend keeps no capture history. Use separate database instances or a separate schema for preview and production so their device sessions remain independent.
