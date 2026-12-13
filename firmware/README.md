# Portable PPG firmware

The ESP32-S3-N16R8 captures 1,000 red and infrared PPG sample pairs per 10-second session at 100 Hz. The device hosts an offline dashboard with Start, Cancel, a live infrared waveform, and JSON export. The optional SSD1306 shows capture status. USB serial reports the result after the sensor stops. Inference and outbound HTTPS are available when their private configuration and model artifact are supplied.

## Run on the Mac while waiting for hardware

```sh
make -C firmware test
make -C firmware replay
```

Open the localhost address printed by `make replay` and enter its temporary dashboard key. The replay server binds only to `127.0.0.1` and runs the same C window and session rules used on the ESP32. It feeds a synthetic waveform at the device cadence and serves the exact embedded browser UI. **Synthetic replay** appears in the dashboard, and its export carries `"source":"replay"`. It supplies no blood-pressure estimate. Stop the server with Ctrl+C.

## System architecture

![System architecture showing the ESP32-S3, its local dashboard, and pending PulseDB and Vercel integration](diagrams/system-architecture.svg)

## Firmware architecture

![Firmware architecture showing the capture worker, shared session state, local HTTP server, and optional HTTPS task](diagrams/firmware-architecture.svg)

## Firmware block diagram

![MAX30102 capture and quality checks, with OLED status and independent JSON over USB serial](diagrams/capture-block.svg)

The [firmware entry point](src/main.c) configures and polls the sensor. [Capture validation](src/ppg_capture.c) checks the completed window. The [session state](src/ppg_session.c) supplies local and remote controls, and the [serial encoder](src/ppg_record.c) reports the result to the Mac.

## USB bench wiring

![The MAX30102 and optional SSD1306 share GPIO 8 for SDA, GPIO 9 for SCL, and a common ground](diagrams/usb-bench-wiring.svg)

| ESP32-S3 board | MAX30102 breakout | SSD1306 OLED | Connection |
| --- | --- | --- | --- |
| GPIO 8 | SDA | SDA | Shared I²C data |
| GPIO 9 | SCL | SCL | Shared I²C clock |
| GND | GND | GND | Common ground |
| 3V3 | VCC or VIN | VCC | Confirm each module accepts 3.3 V input and uses compatible I²C pull-ups before connecting its supply. |

Leave the MAX30102 `INT` pin open. The firmware polls the FIFO over I²C.

Use the GPIO numbers printed on the A130 board, and confirm the breakout pin labels before wiring. This firmware leaves the ESP32's internal I²C pull-ups disabled. Verify that the breakout provides suitable pull-ups on SDA and SCL, or add external pull-ups to a compatible logic rail. The bare MAX30102 chip has separate supply rails. Check the breakout's input requirements before using the dashed power connection. [ESP32-S3 board reference](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [ESP-IDF I²C documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/i2c.html), [MAX30102 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf)

Start with the sensor alone, then add the OLED in parallel as shown. Power the ESP32 by USB for both checks. Keep the TP4056 and battery disconnected until the portable supply is verified. [Hardware bring-up order](../docs/hardware.md#bring-up-order)

### Adding the SSD1306 OLED

Confirm that the M009 is the 128 × 64 **I²C** version, that the labels match the module, and that its supply and pull-ups are compatible with 3.3 V logic. With USB unplugged, connect its **SDA to GPIO 8**, **SCL to GPIO 9**, and **GND to the common ground**, in parallel with the MAX30102. Use the board’s **3V3 → OLED VCC** only if the exact module accepts 3.3 V input. Check the combined bus pull-ups when both modules have onboard resistors. [SSD1306 datasheet](https://www.digikey.com/htmldatasheets/production/2097726/0/0/1/ssd1306.pdf), [ESP-IDF I²C documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/i2c.html)

On boot, the firmware probes `0x3C` and `0x3D`. Before starting the sensor it shows **CAPTURING** and **HOLD FINGER STILL**. After capture it shows **WINDOW OK** or a retry instruction. Refreshes run outside the FIFO loop. If the screen is absent or a transfer fails, USB serial continues. Reset the ESP32 after connecting or troubleshooting the OLED. The first live check is to compare OLED messages against the serial result for both a valid window and a rejected window.

## Test and build

Open this `firmware` folder as a PlatformIO project in VS Code, or run these commands from the repository root.

```sh
pio run -d firmware -e esp32-s3-n16r8
pio run -d firmware -e esp32-s3-replay
```

The sensor environment is the default. The second environment runs the dashboard on an ESP32 with synthetic PPG and bypasses the sensor and OLED. Both use Espressif platform 7.0.1 and ESP-IDF 6.0.1. The host suite covers FIFO and quality checks, OLED writes, session transitions, inference fixtures, the model packer, command expiry, and the replay HTTP flow.

## Connect to the ESP32 dashboard

1. Open the USB serial monitor at 115200 baud. Reset the board if the boot messages have already passed.
2. Join the printed `Portable-PPG-…` Wi-Fi network using the **Wi-Fi password**. Open the access-point URL and enter the separate **Dashboard key** printed in the monitor.
3. Choose **Start capture**. **Cancel** ends the current session; **Export JSON** becomes available after an accepted window. An unavailable device clears the displayed waveform and estimate.

The access point works without internet. `pio run -d firmware -e esp32-s3-n16r8 -t menuconfig` exposes settings under **Portable PPG**. Set the trusted Wi-Fi SSID and password to add LAN access alongside the device access point. The dashboard API requires the printed key on either network. Use the local HTTP console only on the device’s WPA2 access point or a trusted LAN. Leave credentials in the ignored generated SDK configuration. Enable **Repeat captures on USB without Wi-Fi** to restore automatic serial bench capture.

## Loading an experimental model

The firmware accepts an exported ridge model or a bounded forest. A shallow decision tree uses the forest format with one root. `ppg_features()` in [ppg_model.c](src/ppg_model.c) computes the shared six features from a 1,000-sample, 100 Hz infrared window. The order is pulse rate in BPM, half-height width in seconds, normalized rise slope per second, mean normalized pulse area, prominence, and relative inter-beat variability. Use the same implementation and input rate during training and replay.

The [PulseDB training workflow](tools/pulsedb/README.md) fits candidates from the official VitalDB-derived subject files and checks Python predictions against the compiled firmware evaluator. After validating a model for the target device, generate its local header and rebuild the sensor environment.

```sh
python3 firmware/tools/pack_model.py path/to/fitted-model.json firmware/src/ppg_trained_model.h
pio run -d firmware -e esp32-s3-n16r8 -t clean
pio run -d firmware -e esp32-s3-n16r8
```

The input requires `schema: 1`, `dataset: "PulseDB"`, and `kind: "ridge"` or `"forest"`. For ridge, `coefficients` has SBP and DBP rows with an intercept and six weights each. Fold fitted scaling into those coefficients. For forest, `roots` contains global node indices and `nodes` contains `feature`, `threshold`, `left`, and `right` for splits, or `feature: -1`, `sbp`, and `dbp` for leaves. A split uses the left child for values at or below its threshold. The runtime bounds traversal and rejects invalid outputs. The build without a model reports `estimate: null`. Model fixtures verify the software and are used only by the tests.

## Saved-window replay

The [saved-window replay guide](SAVED_REPLAY.md) covers laptop-to-ESP32 feature and prediction checks using the local experimental candidate.

## Optional Vercel transport

The firmware-side HTTPS client is opt-in. Configure the trusted Wi-Fi, the full `https://` sync endpoint, and a per-device bearer token in the ignored SDK settings. It keeps local acquisition and the dashboard operating separately and waits for time synchronization before making verified TLS requests. The [remote dashboard and backend](web/README.md) implement the [device sync contract](DEVICE_SYNC.md) and can run locally with a simulated ESP32. Vercel deployment and physical-device sync are pending.

## First USB bench test

Confirm the A130 module marking and verify that GPIO 8 and GPIO 9 are exposed and free. Check the MAX30102 breakout’s voltage, pin labels, and I²C pull-ups against its documentation. The firmware expects address `0x57`, with SDA on GPIO 8 and SCL on GPIO 9. With power disconnected, join grounds and connect the breakout as its manufacturer specifies. Start with USB power and add the OLED after validating capture with the sensor alone. [ESP32-S3 board reference](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [MAX30102 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf)

```sh
pio device list
pio run -d firmware -t upload
pio device monitor -d firmware -b 115200
```

If more than one serial port is listed, select the ESP32's USB port explicitly with `--upload-port` for upload and `--port` for the monitor. Start each window from the local dashboard unless USB bench mode is enabled. Use these checks to close Revision 1.

| Check | Expected serial result |
| --- | --- |
| Hold a finger still through a full window | `accepted: true`, `sample_count: 1000`, `lost_samples_lower_bound: 0`, and a `samples` array with 1,000 pairs. |
| Lift the finger during capture | The affected window is rejected if the contact drop crosses the configured threshold. Record any missed rejection and tune the threshold with the actual breakout. |
| Verify saturation handling under a controlled bench light source | A window with an ambient-overflow flag or ADC values near the upper rail is rejected with `ambient_overflow` or `clipped`. If the setup never reaches either condition, record the physical saturation test as pending. |
| Try a second capture after restoring contact | A fresh window ID and a fresh result. |
| Power up with the sensor disconnected | Rejected records with `sensor_io`, with no sample payload. |

For a clean bench run, log every attempt until you have 20 accepted windows. Review consecutive window IDs, observed sample spans, signal ranges, and every rejection code. Use those logs to tune the bench thresholds. The ADC thresholds in [ppg_capture.c](src/ppg_capture.c) are initial values and have not been calibrated on a physical breakout.

## Serial record

The firmware prints one newline-delimited JSON object of type `ppg_window` for every completed capture attempt. Cancelled windows are surfaced by the browser session state. Accepted records contain `samples` as ordered `[red, ir]` ADC pairs. Sample `i` has nominal offset `i × sample_period_us` relative to `first_sample_device_us`. That field is an ESP32 monotonic-clock estimate derived from FIFO polling. `observed_span_us` is based on the first and last FIFO observations and helps confirm the actual cadence. It is expected to be close to 9.99 seconds for a complete 100 Hz window.

A rejected record carries a `quality` code, the observed sample count, and the FIFO loss counter's lower bound. A backlog or timing fault can invalidate a window while that counter still reads zero. The later dashboards can use the same codes to distinguish **accepted**, **adjust finger**, **retry capture**, and **check sensor connection**. Treat an earlier result as stale after a failed window.
