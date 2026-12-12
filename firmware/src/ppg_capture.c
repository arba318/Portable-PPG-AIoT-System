#include "ppg_capture.h"

enum {
    // Bench starting values in raw ADC counts. Tune using the actual breakout.
    MINIMUM_SIGNAL_LEVEL = 1000,
    RAIL_GUARD_COUNTS = 4,
    MINIMUM_SIGNAL_RANGE = 50,
};

void ppg_capture_reset(ppg_capture_t *capture)
{
    capture->count = 0;
    capture->fault = PPG_ACCEPTED;
}

void ppg_capture_mark_fault(ppg_capture_t *capture, ppg_result_t fault)
{
    if (capture->fault == PPG_ACCEPTED) {
        capture->fault = fault;
    }
}

bool ppg_capture_push(ppg_capture_t *capture, size_t index, ppg_sample_t sample)
{
    if (capture->fault != PPG_ACCEPTED || capture->count == PPG_WINDOW_SAMPLES) {
        return false;
    }
    if (index != capture->count) {
        ppg_capture_mark_fault(capture, PPG_SAMPLE_SEQUENCE);
        return false;
    }
    if (sample.red > PPG_ADC_MAX || sample.ir > PPG_ADC_MAX) {
        ppg_capture_mark_fault(capture, PPG_INVALID_ADC);
        return false;
    }
    capture->samples[capture->count++] = sample;
    return true;
}

ppg_result_t ppg_capture_result(const ppg_capture_t *capture)
{
    if (capture->fault != PPG_ACCEPTED) {
        return capture->fault;
    }
    if (capture->count < PPG_WINDOW_SAMPLES) {
        return PPG_INCOMPLETE;
    }

    uint32_t red_min = PPG_ADC_MAX;
    uint32_t ir_min = PPG_ADC_MAX;
    uint32_t red_max = 0;
    uint32_t ir_max = 0;
    for (size_t index = 0; index < capture->count; ++index) {
        const ppg_sample_t sample = capture->samples[index];
        if (sample.red < red_min) red_min = sample.red;
        if (sample.ir < ir_min) ir_min = sample.ir;
        if (sample.red > red_max) red_max = sample.red;
        if (sample.ir > ir_max) ir_max = sample.ir;
    }
    if (red_max >= PPG_ADC_MAX - RAIL_GUARD_COUNTS || ir_max >= PPG_ADC_MAX - RAIL_GUARD_COUNTS) {
        return PPG_CLIPPED;
    }
    if (red_min < MINIMUM_SIGNAL_LEVEL || ir_min < MINIMUM_SIGNAL_LEVEL) {
        return PPG_CONTACT_LOST;
    }
    if (red_max - red_min < MINIMUM_SIGNAL_RANGE || ir_max - ir_min < MINIMUM_SIGNAL_RANGE) {
        return PPG_FLAT;
    }
    return PPG_ACCEPTED;
}

const char *ppg_result_name(ppg_result_t result)
{
    switch (result) {
        case PPG_ACCEPTED: return "accepted";
        case PPG_INCOMPLETE: return "incomplete";
        case PPG_SAMPLE_SEQUENCE: return "sample_sequence";
        case PPG_INVALID_ADC: return "invalid_adc";
        case PPG_CONTACT_LOST: return "contact_lost";
        case PPG_CLIPPED: return "clipped";
        case PPG_FLAT: return "flat_signal";
        case PPG_SENSOR_NOT_FOUND: return "sensor_not_found";
        case PPG_SENSOR_IO: return "sensor_io";
        case PPG_SENSOR_RESET: return "sensor_reset";
        case PPG_FIFO_BACKLOG: return "fifo_backlog";
        case PPG_FIFO_OVERFLOW: return "fifo_overflow";
        case PPG_AMBIENT_OVERFLOW: return "ambient_overflow";
        case PPG_CAPTURE_TIMING: return "capture_timing";
    }
    return "unknown";
}
