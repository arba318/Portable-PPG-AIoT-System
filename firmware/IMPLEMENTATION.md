# Firmware completion without hardware

**Goal** — Build and exercise the firmware paths that can be verified while the ESP32-S3, MAX30102 and OLED are still pending.

**Architecture** — Separate the capture worker from the HTTP and Wi-Fi tasks. An ID-scoped session accepts or rejects exactly one window. Browser requests and optional cloud commands use the same session transitions.

**Tech stack** — ESP-IDF 6.0.1, PlatformIO, portable C, and an embedded offline browser interface.

- [x] Write host tests for start, busy, cancel, stale completion, capture progress, downsampled waveform, and accepted-only export. Implement the portable session and JSON contract.
- [x] Link the worker to protected Wi-Fi access-point mode and HTTP controls. Keep sensor-only USB bench mode as a build option. Provide a synthetic replay build and exercise the shared capture rules on the Mac.
- [x] Implement PPG feature extraction, model artifact validation, and inference. Verify the numerical path with synthetic inputs. A trained artifact and final model selection depend on PulseDB training and board benchmarking.
- [x] Implement scoped, opt-in outbound HTTPS telemetry and expiring commands, with an explicit server contract. Verify the command parser and build with networking enabled.
- [x] Build physical and replay variants for the ESP32-S3 and check the UI with replay fixtures.
- [x] Freeze full-resolution PulseDB fixtures, generate the laptop reference, and prepare the serial comparison for the ESP32-S3 saved-window test.
- [ ] Run the saved-window comparison on the actual ESP32-S3 and record numerical differences, internal heap, and processing time.
- [ ] Confirm I²C, Wi-Fi, timing, heap, and OLED behavior on the actual device when it arrives.
- [ ] Fit a PulseDB artifact, verify model parity and resource use, and exercise the authenticated Vercel endpoint from the device.

Git staging, commits, and pushes are handled by the project owner.
