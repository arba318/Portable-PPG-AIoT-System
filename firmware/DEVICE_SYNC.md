# ESP32 to Vercel sync contract

The device is the source of truth for capture state. The ESP32 client is implemented in [ppg_cloud.c](src/ppg_cloud.c). Configure the server URL and device token only when a matching HTTPS endpoint is ready.

## Request

The ESP32 posts a JSON body to the configured HTTPS URL with `Authorization: Bearer <device-token>`. The endpoint authenticates the token against its own device record. The browser operator's account is a separate credential.

| Field | Meaning |
| --- | --- |
| `schema_version` | Payload format version `1`. |
| `boot_id` | Nonzero device-generated identifier for the current sync boot. |
| `ack` | Last command sequence consumed in that boot, or `0` before any command. |
| `ack_applied` | Whether the command changed the device session. A busy start or stale cancel is consumed with `false`. |
| `ack_session_id` | The ID returned by a successful start, or the ID named in a cancel command. |
| `state` | Session ID, phase, quality, capture count, fixed target count, 25 Hz ordered waveform prefix, and an estimate or `null`. |

The interval is approximately 1.5 seconds plus network time. Later snapshots supersede earlier snapshots. Deduplicate by authenticated device, boot ID, and session ID. The waveform is a bounded prefix, so retries do not append duplicate points. Record arrival time on the server and mark the device stale if updates stop. Use a short retention policy for waveforms. Browser controls should wait for the device acknowledgement and state transition.

## Reply

Return `204 No Content` for no command. For a command return `200 OK` and the following plain-text form. Send a single line and optionally one terminal newline.

```text
PPG1 <boot-id> <sequence> <expiry-unix-seconds> start 0
PPG1 <boot-id> <sequence> <expiry-unix-seconds> cancel <session-id>
```

Use strictly increasing positive 32-bit sequence numbers per boot ID. Only issue a command for the boot ID in the current authenticated request. Use a near-term expiration, at most 60 seconds in the future from the device clock. Repeat the same pending command until it is acknowledged or expires. A cancelled or superseded capture cannot publish a result. An unacknowledged Start is not proof that capture began.

The ESP32 uses the default certificate bundle, requires a synchronized clock, and rejects redirects. Synthetic replay and USB bench mode do not send remote traffic. Integration still requires an authenticated Vercel endpoint and an actual ESP32 connection.
