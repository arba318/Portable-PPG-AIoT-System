#ifndef PPG_SAVED_REPLAY

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "max30102_fifo.h"
#include "ppg_cloud.h"
#include "ppg_device.h"
#include "ppg_local.h"
#include "ppg_model.h"
#include "ppg_oled.h"
#include "ppg_record.h"
#include "ppg_replay.h"
#include "sdkconfig.h"

enum {
    I2C_SDA_GPIO = 8,
    I2C_SCL_GPIO = 9,
    I2C_TRANSFER_TIMEOUT_MS = 25,
    I2C_SPEED_HZ = 100000,
    SENSOR_ADDRESS = 0x57,
    SENSOR_PART_ID = 0x15,
    OLED_ADDRESS_LOW = 0x3c,
    OLED_ADDRESS_HIGH = 0x3d,
    REG_INTERRUPT_STATUS = 0x00,
    REG_FIFO_WRITE_POINTER = 0x04,
    REG_FIFO_DATA = 0x07,
    REG_FIFO_CONFIG = 0x08,
    REG_MODE = 0x09,
    REG_SPO2_CONFIG = 0x0a,
    REG_RED_LED_CURRENT = 0x0c,
    REG_IR_LED_CURRENT = 0x0d,
    REG_PART_ID = 0xff,
    MODE_RED_AND_IR = 0x03,
    MODE_RESET = 0x40,
    MODE_SHUTDOWN = 0x80,
    SPO2_100_HZ_18_BIT = 0x27,
    INITIAL_LED_CURRENT = 0x24,
    WARMUP_SAMPLES = PPG_SAMPLE_RATE_HZ / 2,
    POLL_INTERVAL_MS = 5,
    MAX_POLL_GAP_US = 150000,
    MAX_IDLE_US = 200000,
    WINDOW_SPAN_TOLERANCE_US = 400000,
};

static const char *TAG = "ppg";
static ppg_capture_t capture;
static float infrared[PPG_WINDOW_SAMPLES];

typedef struct {
    int64_t first_sample_observed_us;
    int64_t last_sample_observed_us;
    unsigned int lost_samples_lower_bound;
} capture_metadata_t;

static esp_err_t read_registers(i2c_master_dev_handle_t sensor, uint8_t reg,
                                uint8_t *data, size_t length)
{
    return i2c_master_transmit_receive(sensor, &reg, 1, data, length, I2C_TRANSFER_TIMEOUT_MS);
}

static esp_err_t write_register(i2c_master_dev_handle_t sensor, uint8_t reg, uint8_t value)
{
    const uint8_t message[] = {reg, value};
    return i2c_master_transmit(sensor, message, sizeof(message), I2C_TRANSFER_TIMEOUT_MS);
}

static bool write_oled(void *context, const uint8_t *data, size_t length)
{
    i2c_master_dev_handle_t handle = context;
    return i2c_master_transmit(handle, data, length, I2C_TRANSFER_TIMEOUT_MS) == ESP_OK;
}

static ppg_oled_t connect_oled(i2c_master_bus_handle_t bus)
{
    const uint8_t addresses[] = {OLED_ADDRESS_LOW, OLED_ADDRESS_HIGH};
    for (size_t index = 0; index < sizeof(addresses); ++index) {
        const uint8_t address = addresses[index];
        if (i2c_master_probe(bus, address, I2C_TRANSFER_TIMEOUT_MS) != ESP_OK) continue;

        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = I2C_SPEED_HZ,
        };
        i2c_master_dev_handle_t handle;
        if (i2c_master_bus_add_device(bus, &config, &handle) == ESP_OK) {
            const ppg_oled_t display = {.write = write_oled, .context = handle};
            if (ppg_oled_init(&display)) {
                ESP_LOGI(TAG, "SSD1306 ready at I2C address 0x%02x", (unsigned int)address);
                return display;
            }
            i2c_master_bus_rm_device(handle);
        }
    }
    ESP_LOGI(TAG, "OLED unavailable. Capture output is available over USB serial.");
    return (ppg_oled_t){0};
}

static void show_oled_status(ppg_oled_t *display, ppg_oled_screen_t screen)
{
    if (display->write && !ppg_oled_show(display, screen)) {
        i2c_master_bus_rm_device(display->context);
        *display = (ppg_oled_t){0};
        ESP_LOGW(TAG, "OLED refresh failed. Continuing capture over USB serial.");
    }
}

static ppg_result_t configure_sensor(i2c_master_dev_handle_t sensor)
{
    uint8_t value;
    if (read_registers(sensor, REG_PART_ID, &value, 1) != ESP_OK) return PPG_SENSOR_IO;
    if (value != SENSOR_PART_ID) return PPG_SENSOR_NOT_FOUND;
    if (write_register(sensor, REG_MODE, MODE_RESET) != ESP_OK) return PPG_SENSOR_IO;

    const int64_t reset_deadline_us = esp_timer_get_time() + 100000;
    do {
        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
        if (read_registers(sensor, REG_MODE, &value, 1) != ESP_OK) return PPG_SENSOR_IO;
        if (esp_timer_get_time() > reset_deadline_us) return PPG_SENSOR_RESET;
    } while ((value & MODE_RESET) != 0);

    const uint8_t clear_fifo[] = {REG_FIFO_WRITE_POINTER, 0, 0, 0};
    // Disable averaging and rollover. The threshold leaves eight FIFO slots free.
    if (write_register(sensor, REG_FIFO_CONFIG, MAX30102_FIFO_DEPTH - MAX30102_FIFO_LIMIT) != ESP_OK ||
        write_register(sensor, REG_SPO2_CONFIG, SPO2_100_HZ_18_BIT) != ESP_OK ||
        write_register(sensor, REG_RED_LED_CURRENT, INITIAL_LED_CURRENT) != ESP_OK ||
        write_register(sensor, REG_IR_LED_CURRENT, INITIAL_LED_CURRENT) != ESP_OK ||
        i2c_master_transmit(sensor, clear_fifo, sizeof(clear_fifo), I2C_TRANSFER_TIMEOUT_MS) != ESP_OK ||
        read_registers(sensor, REG_INTERRUPT_STATUS, &value, 1) != ESP_OK ||
        write_register(sensor, REG_MODE, MODE_RED_AND_IR) != ESP_OK) {
        return PPG_SENSOR_IO;
    }
    return PPG_ACCEPTED;
}

static ppg_result_t fifo_fault(max30102_fifo_state_t state)
{
    switch (state) {
        case MAX30102_FIFO_READY: return PPG_ACCEPTED;
        case MAX30102_FIFO_OVERFLOW: return PPG_FIFO_OVERFLOW;
        case MAX30102_FIFO_BACKLOG: return PPG_FIFO_BACKLOG;
        case MAX30102_FIFO_AMBIENT_OVERFLOW: return PPG_AMBIENT_OVERFLOW;
        case MAX30102_FIFO_SENSOR_RESET: return PPG_SENSOR_RESET;
    }
    return PPG_SENSOR_IO;
}

static ppg_result_t acquire_window(i2c_master_dev_handle_t sensor, uint32_t session_id,
                                  capture_metadata_t *metadata)
{
    uint8_t bytes[MAX30102_FIFO_LIMIT * MAX30102_SAMPLE_BYTES];
    unsigned int warmup_remaining = WARMUP_SAMPLES;
    int64_t previous_poll_us = esp_timer_get_time();
    int64_t previous_sample_us = previous_poll_us;
    while (capture.count < PPG_WINDOW_SAMPLES) {
        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
        if (ppg_device_active_id() != session_id) return PPG_INCOMPLETE;

        uint8_t status;
        uint8_t pointers[3];
        // Select the burst before checking the status that FIFO reads can clear.
        if (read_registers(sensor, REG_FIFO_WRITE_POINTER, pointers, sizeof(pointers)) != ESP_OK ||
            read_registers(sensor, REG_INTERRUPT_STATUS, &status, 1) != ESP_OK) {
            return PPG_SENSOR_IO;
        }
        const int64_t observation_us = esp_timer_get_time();
        const max30102_fifo_t fifo = max30102_fifo_snapshot(status, pointers[0], pointers[1], pointers[2]);
        metadata->lost_samples_lower_bound += fifo.lost_lower_bound;
        if (fifo.state != MAX30102_FIFO_READY) return fifo_fault(fifo.state);
        if (observation_us - previous_poll_us > MAX_POLL_GAP_US) return PPG_CAPTURE_TIMING;
        previous_poll_us = observation_us;
        if (observation_us - previous_sample_us > MAX_IDLE_US) return PPG_CAPTURE_TIMING;
        if (fifo.unread == 0) continue;

        if (read_registers(sensor, REG_FIFO_DATA, bytes, fifo.unread * MAX30102_SAMPLE_BYTES) != ESP_OK) {
            return PPG_SENSOR_IO;
        }
        previous_sample_us = observation_us;
        for (size_t index = 0; index < fifo.unread && capture.count < PPG_WINDOW_SAMPLES; ++index) {
            if (warmup_remaining > 0) {
                --warmup_remaining;
                continue;
            }
            // Each FIFO snapshot gives a host observation of the newest unread sample.
            // Earlier samples in the same batch are positioned on the nominal grid.
            const int64_t observed_sample_us =
                observation_us - (int64_t)(fifo.unread - 1 - index) * PPG_SAMPLE_PERIOD_US;
            if (capture.count == 0) metadata->first_sample_observed_us = observed_sample_us;
            metadata->last_sample_observed_us = observed_sample_us;
            const ppg_sample_t sample = max30102_decode_sample(bytes + index * MAX30102_SAMPLE_BYTES);
            if (!ppg_capture_push(&capture, capture.count, sample)) return capture.fault;
            if (!ppg_device_sample(session_id, sample)) return PPG_INCOMPLETE;
        }
    }

    const int64_t nominal_span_us = (PPG_WINDOW_SAMPLES - 1) * PPG_SAMPLE_PERIOD_US;
    const int64_t measured_span_us = metadata->last_sample_observed_us - metadata->first_sample_observed_us;
    if (measured_span_us < nominal_span_us - WINDOW_SPAN_TOLERANCE_US ||
        measured_span_us > nominal_span_us + WINDOW_SPAN_TOLERANCE_US) {
        return PPG_CAPTURE_TIMING;
    }
    return PPG_ACCEPTED;
}

static ppg_result_t acquire_replay(uint32_t session_id, capture_metadata_t *metadata)
{
    TickType_t wake = xTaskGetTickCount();
    for (size_t index = 0; index < PPG_WINDOW_SAMPLES; ++index) {
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(PPG_SAMPLE_PERIOD_US / 1000));
        const ppg_sample_t sample = ppg_replay_sample(index);
        if (!ppg_device_sample(session_id, sample)) return PPG_INCOMPLETE;
        if (!ppg_capture_push(&capture, index, sample)) return capture.fault;
        const int64_t observed = esp_timer_get_time();
        if (index == 0) metadata->first_sample_observed_us = observed;
        metadata->last_sample_observed_us = observed;
    }
    return PPG_ACCEPTED;
}

void app_main(void)
{
    ESP_ERROR_CHECK(ppg_device_init(esp_random()) ? ESP_OK : ESP_ERR_NO_MEM);
    const bool replay = ppg_device_source()[0] == 'r';
    i2c_master_dev_handle_t sensor = NULL;
    ppg_oled_t display = {0};
    if (!replay) {
        i2c_master_bus_handle_t bus;
        const i2c_master_bus_config_t bus_config = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = I2C_SDA_GPIO,
            .scl_io_num = I2C_SCL_GPIO,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));
        const i2c_device_config_t device_config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = SENSOR_ADDRESS,
            .scl_speed_hz = I2C_SPEED_HZ,
        };
        ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device_config, &sensor));
        display = connect_oled(bus);
    }
    const esp_err_t network = ppg_local_start();
    const bool usb_bench = network != ESP_OK;
    if (!usb_bench) {
        ppg_cloud_start();
        show_oled_status(&display, PPG_OLED_READY);
    }
    if (usb_bench) ESP_LOGI(TAG, "Automatic USB capture: %s", esp_err_to_name(network));
    if (replay) ESP_LOGW(TAG, "Synthetic replay source active");
    for (;;) {
        if (usb_bench) ppg_device_start();
        const uint32_t window_id = ppg_device_claim();
        if (window_id == 0) {
            vTaskDelay(pdMS_TO_TICKS(25));
            continue;
        }
        ppg_capture_reset(&capture);
        capture_metadata_t metadata = {0};
        // Refresh before the sensor starts filling its FIFO, then again after capture ends.
        show_oled_status(&display, PPG_OLED_CAPTURING);
        ppg_result_t result;
        if (replay) {
            result = acquire_replay(window_id, &metadata);
        } else if ((result = configure_sensor(sensor)) == PPG_ACCEPTED) {
            result = acquire_window(sensor, window_id, &metadata);
            const esp_err_t stop_error = write_register(sensor, REG_MODE, MODE_SHUTDOWN | MODE_RED_AND_IR);
            if (result == PPG_ACCEPTED && stop_error != ESP_OK) result = PPG_SENSOR_IO;
        }
        ppg_capture_mark_fault(&capture, result);
        const ppg_record_metadata_t record = {
            .first_sample_device_us = metadata.first_sample_observed_us,
            .observed_span_us = metadata.last_sample_observed_us - metadata.first_sample_observed_us,
            .lost_samples_lower_bound = metadata.lost_samples_lower_bound,
            .synthetic = replay,
        };
        float sbp = 0, dbp = 0;
        bool estimate = false;
        if (!replay && ppg_frozen_model.kind != PPG_MODEL_NONE && ppg_capture_result(&capture) == PPG_ACCEPTED) {
            float features[PPG_FEATURE_COUNT];
            for (size_t i = 0; i < capture.count; ++i) infrared[i] = (float)capture.samples[i].ir;
            estimate = ppg_features(infrared, features) && ppg_model_predict(&ppg_frozen_model, features, &sbp, &dbp);
        }
        if (!ppg_device_finish(window_id, &capture, &record, estimate, sbp, dbp)) {
            if (ppg_device_active_id() == 0) show_oled_status(&display, PPG_OLED_CANCELLED);
            continue; // A cancelled or superseded window cannot publish its stale result.
        }
        show_oled_status(&display, ppg_oled_result_screen(ppg_capture_result(&capture)));
        ppg_record_write(stdout, window_id, &capture, &record);
        fflush(stdout);
        if (usb_bench) vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

#endif // PPG_SAVED_REPLAY
