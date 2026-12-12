# Portable PPG AIoT system

## Goal and scope

Deliver a reproducible experimental system that captures live fingertip PPG, rejects unusable windows, runs a trained SBP/DBP model on the ESP32, and presents the same measurement session through a local dashboard and an authenticated Vercel dashboard. The release includes firmware, model training and export, both dashboards, tests, setup instructions, and the actual verification results.

The supplied course deck establishes the starting hardware, model candidates, 10-second windows, and separate dataset, device, and deployment evaluations. The project request adds Vercel hosting and retains the local interface. The dates, budget, and optional extensions in the deck are reference material. The output is an experimental estimate for research and demonstration. The dashboards label it accordingly and provide no medical alerts or treatment guidance. [FDA safety communication](https://www.fda.gov/medical-devices/safety-communications/do-not-use-unauthorized-devices-measuring-blood-pressure-fda-safety-communication)

## Approaches

**Selected approach.** The ESP32 serves the local dashboard and connects outbound to Vercel over HTTPS. A phone can run a local session over the device’s password-protected Wi-Fi when there is no internet. In cloud mode, the dashboard sends commands through a backend and the same device state machine executes them. This preserves a portable demo and avoids public inbound access to the ESP32.

**Alternative considered.** A laptop gateway could serve the local dashboard and handle internet connectivity. That would reduce ESP32 networking and flash use, but every demo would require a laptop running the gateway. The device-hosted approach depends on passing a realistic ESP32 memory and concurrency test during bring-up. [ESP-IDF HTTP server](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/protocols/esp_http_server.html)

## Firmware and signals

- Build in VS Code through PlatformIO using the ESP-IDF framework. Target the ESP32 DevKit V1 in the deck provisionally and verify the exact board, MAX30102 breakout and pinout before flashing or wiring. Use USB for initial bring-up and validate the exact battery and regulator hardware separately before accepting portable power. [PlatformIO board documentation](https://docs.platformio.org/en/latest/boards/espressif32/esp32doit-devkit-v1.html)
- Acquire red and infrared FIFO samples with monotonic sample timing, overflow accounting, and a fixed-size capture buffer. Start with 100 Hz and 1,000 samples per 10-second window. PulseDB uses 125 Hz, which the MAX30102 does not offer as a native setting. Convert benchmark windows to the device rate with documented anti-aliasing before passing them through the same causal model preprocessing. Measure actual sensor cadence on the board. [MAX30102 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf), [PulseDB paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC9944565/)
- Use one live optical channel for inference, provisionally infrared. Keep red for waveform display and hardware-quality checks. Keep live-device checks such as FIFO loss and clipping separate from morphology rules that can run on both live recordings and PulseDB. Share the preprocessing and feature implementation between native replay and ESP32 firmware. Use timing, width, slope, area and relative-amplitude features that do not depend on absolute ADC scale.
- Give the ESP32 ownership of session state. Start allocates a new session ID, cancel terminates the matching session, and a rejected, cancelled, disconnected, or stale window cannot surface as a current estimate. Acquisition is independent of the dashboard and cloud tasks. Local and remote commands share the same guarded transitions.

## Training and export

- Import a reproducible, locally obtained PulseDB subset with subject IDs, `PPG_Raw`, `SegSBP`, and `SegDBP`. Use the team's existing subset if supplied and suitable, or obtain a documented PulseDB–Vital subset from an authorized source. Record source, subset parameters, split seed, subject counts, and exclusions. `PPG_Raw` is amplitude-normalized by the dataset authors. Use arterial pressure only for label derivation already supplied in the dataset. [PulseDB repository](https://github.com/pulselabteam/PulseDB), [dataset supplement](https://eceweb1.rutgers.edu/~laleh/files/PulseDB.pdf)
- Compare ridge regression, a shallow decision tree, and a constrained random forest against a training-mean baseline. Use identical subject-separated train, validation and test groups, with train-only scaling and validation-only tuning. Select the candidate using validation error and measured device resource costs. Freeze its features, scaling, weights or tree tables, version, and manifest before evaluating the held-out test set.
- Report SBP and DBP MAE, RMSE, bias and error standard deviation with subject and window counts plus acceptance coverage. Preserve the holdout for final reporting. Live MAX30102 signal feasibility and laptop–ESP32 numerical agreement are distinct outcomes from transfer accuracy on live fingertip signals.

## Local and hosted dashboards

- Use one responsive session screen and a shared event schema in `web/`. Package its local assets into firmware and build the hosted version with the Vercel API. Keep acquisition and inference independent of either dashboard. While the ESP32 is on a trusted Wi-Fi network, the local and hosted dashboards can observe and control the same session. Loss of internet leaves the LAN dashboard usable. Without a router, the device provides its own password-protected access point. The hosted build uses authenticated Vercel endpoints and a small managed Postgres store for current device state, commands, and short-lived waveform batches. [Vercel storage integrations](https://vercel.com/docs/marketplace-storage)
- The ESP32 makes outbound HTTPS requests with a per-device credential. Submit sequence-numbered waveform batches during an active session and poll for expiring, idempotent start/cancel commands. Use timestamps and acknowledgements so the browser can distinguish pending commands, device execution, stale telemetry, and logouts. Restrict hosted access to the operator account. Keep remote mode opt-in and short-lived by default, with no participant identifiers or persistent session history. Keep live recordings out of GitHub and export session data explicitly through JSON.
- Show connection mode and freshness, waveform, capture progress, and a short explanation when a window is rejected. Show experimental SBP/DBP only after acceptance. Expose Start, Cancel, and Export JSON as standard keyboard-operable controls. Use text alongside color for states and announce state changes without announcing waveform updates. Use locally bundled assets so the offline build makes no external requests. Verify phone and desktop views with actual device data.

```text
Portable PPG                    Local Wi-Fi · Device connected
Live waveform                   Capturing · 6 of 10 seconds
Signal quality                  Hold your finger still
Experimental SBP / DBP          Awaiting an accepted window
[Start capture]   [Cancel]      [Export JSON]
```

## Repository and delivery

Use a Git monorepo with `firmware/` for PlatformIO and ESP-IDF, `model/` for training and export, `web/` for dashboard and APIs, and `docs/` for setup and evidence. Use GitHub Actions for firmware compilation, replay checks, and dashboard tests. Use GitHub branches and Vercel previews with separate secrets, then tag the verified release. Keep data sources, private configuration, and credentials out of Git. [Vercel environments](https://vercel.com/docs/deployments/environments)

## Five planned revisions

| Revision | Deliverable | Exit check |
| --- | --- | --- |
| 1. Hardware and capture | Toolchain, MAX30102 FIFO driver, USB bench setup and local capture | Flash and collect ordered 10-second windows. Record dropped samples and show that contact loss, saturation and incomplete captures suppress the result. |
| 2. Model benchmark | Reproducible PulseDB ingest, three candidates, baseline and frozen model | Audit disjoint subject splits. Measure candidate resource use on the board, freeze the selected model, then report held-out error and coverage. Produce a deterministic export. |
| 3. On-device inference | Shared features, ESP32 model and replay tool | Replay identical saved windows, check quality decisions and feature agreement, and compare both predictions. Record minimum free heap and latency under concurrent acquisition and Wi-Fi. Validate battery-powered capture with the confirmed module. |
| 4. Local and hosted integration | Offline dashboard, Vercel dashboard, authenticated telemetry and controls | Start, cancel, accept, reject and export from both modes. Run the local flow with internet disabled. Test stale state, expired commands, reconnection, and concurrent commands from both views. |
| 5. Release verification | GitHub CI, Vercel release, setup guide, tagged firmware/model, and test evidence | Run a clean-checkout build and real-device acceptance on both paths. Fix failures and rerun affected checks before marking the release complete. |

Five revisions are a planning estimate. A failed acceptance check adds a targeted revision. Proposed engineering targets to confirm during bring-up are zero undetected gaps, zero lost samples across 20 clean bench captures per mode, laptop-to-ESP32 prediction difference at or below 0.1 mmHg on the replay fixtures, and p95 processing below 250 ms after the last sample. The parity tolerance describes implementation agreement. Model accuracy is reported separately. Score the frozen candidate against the baseline and explicitly record any failure to improve on it. The deck specifies reporting accuracy metrics. Add any course-mandated score or live reference comparison to the acceptance criteria before freezing the evaluation split. Release requires real hardware, usable PulseDB files and access to the target GitHub and Vercel projects.
