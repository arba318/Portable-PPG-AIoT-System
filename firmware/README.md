# Revision 1 PPG capture

The target is the ESP32-S3-N16R8 with a MAX30102 breakout and an optional SSD1306 OLED in the [project materials](../docs/hardware.md). PlatformIO uses the ESP32-S3-DevKitC-1 board definition with 16 MB flash. The ESP-IDF application checks the sensor, configures 100 Hz red and infrared capture, discards 50 startup samples, and processes one 1,000-pair window at a time. It stops acquisition before sending the record over USB serial, then waits one second before the next attempt. The OLED shows capture status and the serial record carries the PPG samples.

## Firmware block diagram

![MAX30102 capture and quality checks, with OLED status and independent JSON over USB serial](diagrams/capture-block.svg)

The [firmware entry point](src/main.c) configures and polls the sensor. [Capture validation](src/ppg_capture.c) checks the completed window, and the [serial encoder](src/ppg_record.c) reports the result to the Mac.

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
make -C firmware test
pio run -d firmware
```

The Mac tests use synthetic red/IR data, FIFO register bytes, and the same C validation and JSON encoder compiled for the ESP32. They exercise complete and incomplete windows, sample order, rollover arithmetic, overflow, clipping, contact loss, flat signals, and transport errors. Address and undefined-behavior sanitizers run with the host tests. The build pins PlatformIO's Espressif platform to 7.0.1 with ESP-IDF 6.0.1.

## First USB bench test

Confirm the A130 module marking and verify that GPIO 8 and GPIO 9 are exposed and free. Check the MAX30102 breakout’s voltage, pin labels, and I²C pull-ups against its documentation. The firmware expects address `0x57`, with SDA on GPIO 8 and SCL on GPIO 9. With power disconnected, join grounds and connect the breakout as its manufacturer specifies. Start with USB power and add the OLED after validating capture with the sensor alone. [ESP32-S3 board reference](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [MAX30102 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf)

```sh
pio device list
pio run -d firmware -t upload
pio device monitor -d firmware -b 115200
```

If more than one serial port is listed, select the ESP32's USB port explicitly with `--upload-port` for upload and `--port` for the monitor. Use these checks to close Revision 1.

| Check | Expected serial result |
| --- | --- |
| Hold a finger still through a full window | `accepted: true`, `sample_count: 1000`, `lost_samples_lower_bound: 0`, and a `samples` array with 1,000 pairs. |
| Lift the finger during capture | The affected window is rejected if the contact drop crosses the configured threshold. Record any missed rejection and tune the threshold with the actual breakout. |
| Verify saturation handling under a controlled bench light source | A window with an ambient-overflow flag or ADC values near the upper rail is rejected with `ambient_overflow` or `clipped`. If the setup never reaches either condition, record the physical saturation test as pending. |
| Try a second capture after restoring contact | A fresh window ID and a fresh result. |
| Power up with the sensor disconnected | Rejected records with `sensor_io`, with no sample payload. |

For a clean bench run, log every attempt until you have 20 accepted windows. Review consecutive window IDs, observed sample spans, signal ranges, and every rejection code. Use those logs to tune the bench thresholds. The ADC thresholds in [ppg_capture.c](src/ppg_capture.c) are initial values and have not been calibrated on a physical breakout.

## Serial record

The firmware prints one newline-delimited JSON object of type `ppg_window` for every attempt. Accepted records contain `samples` as ordered `[red, ir]` ADC pairs. For replay, sample `i` has nominal offset `i × sample_period_us` relative to `first_sample_device_us`. That field is an ESP32 monotonic-clock estimate derived from FIFO polling. `observed_span_us` is based on the first and last FIFO observations and helps confirm the actual cadence. It is expected to be close to 9.99 seconds for a complete 100 Hz window.

A rejected record carries a `quality` code, the observed sample count, and the FIFO loss counter's lower bound. A backlog or timing fault can invalidate a window while that counter still reads zero. The later dashboards can use the same codes to distinguish **accepted**, **adjust finger**, **retry capture**, and **check sensor connection**. Treat an earlier result as stale after a failed window.
