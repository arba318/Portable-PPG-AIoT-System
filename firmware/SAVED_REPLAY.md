# Saved-window ESP32 replay

The saved-window build feeds the same full-resolution, 100 Hz infrared inputs to the laptop and ESP32 implementations of `ppg_features()` and `ppg_model_predict()`. The fixture contains three accepted PulseDB windows and one flat synthetic window that must be rejected. The test build writes to USB serial and requires only the ESP32-S3. The alternative `esp32-s3-replay` build exercises the synthetic dashboard flow.

## Generate and build

From the repository root, use the [PulseDB environment and 84-subject benchmark](tools/pulsedb/README.md). The repository ignores the local inputs, results, and generated fixture header.

```sh
.venv-pulsedb/bin/python firmware/tools/pulsedb/make_saved_replay.py \
  firmware/.pulsedb/v1_0/PulseDB_Vital \
  firmware/.pulsedb/v1_0/official-cohort-84.json \
  firmware/.pulsedb/calibration-free-84 \
  firmware/.pulsedb/saved-replay

pio run -d firmware -e esp32-s3-saved-replay
```

The generator checks the cohort and raw file hashes against the benchmark, then compiles the shared C code on the laptop to create `reference.json` and `laptop.log`. The fixture ID binds the exact float32 waveforms and model to the serial results.

## Run on the ESP32-S3

```sh
pio run -d firmware -e esp32-s3-saved-replay -t upload
pio device monitor -d firmware -e esp32-s3-saved-replay \
  | tee firmware/.pulsedb/saved-replay/esp32.log
```

Capture one complete run. If the monitor opens after the output, press the board's Reset button once. Stop the monitor after the `"complete":4` record. If multiple USB serial ports are present, select the device port for both upload and monitor.

```sh
python3 firmware/tools/check_saved_replay.py \
  firmware/.pulsedb/saved-replay/reference.json \
  firmware/.pulsedb/saved-replay/esp32.log
```

The comparison requires matching case order, outcomes, and fixture ID. Accepted features use a tolerance of 0.0001 absolute or relative. Each SBP and DBP prediction must agree within 0.1 mmHg. The summary also reports peak feature-and-prediction time across these cases and the lowest free internal heap observed since boot.

This board-only test covers numerical agreement and idle processing cost. The [live USB bench procedure](README.md#first-usb-bench-test) covers sensor cadence, FIFO loss, OLED behavior, and capture quality. Acquisition with Wi-Fi and dashboard traffic needs a separate resource measurement. Use the regular `esp32-s3-n16r8` environment for live bring-up.
