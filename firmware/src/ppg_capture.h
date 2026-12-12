#ifndef PPG_CAPTURE_H
#define PPG_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    PPG_SAMPLE_RATE_HZ = 100,
    PPG_SAMPLE_PERIOD_US = 1000000 / PPG_SAMPLE_RATE_HZ,
    PPG_WINDOW_SAMPLES = 10 * PPG_SAMPLE_RATE_HZ,
    PPG_ADC_MAX = (1 << 18) - 1,
};

typedef struct {
    uint32_t red;
    uint32_t ir;
} ppg_sample_t;

typedef enum {
    PPG_ACCEPTED,
    PPG_INCOMPLETE,
    PPG_SAMPLE_SEQUENCE,
    PPG_INVALID_ADC,
    PPG_CONTACT_LOST,
    PPG_CLIPPED,
    PPG_FLAT,
    PPG_SENSOR_NOT_FOUND,
    PPG_SENSOR_IO,
    PPG_SENSOR_RESET,
    PPG_FIFO_BACKLOG,
    PPG_FIFO_OVERFLOW,
    PPG_AMBIENT_OVERFLOW,
    PPG_CAPTURE_TIMING,
} ppg_result_t;

typedef struct {
    ppg_sample_t samples[PPG_WINDOW_SAMPLES];
    size_t count;
    ppg_result_t fault;
} ppg_capture_t;

void ppg_capture_reset(ppg_capture_t *capture);
bool ppg_capture_push(ppg_capture_t *capture, size_t index, ppg_sample_t sample);
void ppg_capture_mark_fault(ppg_capture_t *capture, ppg_result_t fault);
ppg_result_t ppg_capture_result(const ppg_capture_t *capture);
const char *ppg_result_name(ppg_result_t result);

#endif
