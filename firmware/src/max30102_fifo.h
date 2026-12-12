#ifndef MAX30102_FIFO_H
#define MAX30102_FIFO_H

#include "ppg_capture.h"

enum {
    MAX30102_FIFO_DEPTH = 32,
    MAX30102_FIFO_LIMIT = 24,
    MAX30102_SAMPLE_BYTES = 6,
};

typedef enum {
    MAX30102_FIFO_READY,
    MAX30102_FIFO_OVERFLOW,
    MAX30102_FIFO_BACKLOG,
    MAX30102_FIFO_AMBIENT_OVERFLOW,
    MAX30102_FIFO_SENSOR_RESET,
} max30102_fifo_state_t;

typedef struct {
    max30102_fifo_state_t state;
    uint8_t unread;
    uint8_t lost_lower_bound;
} max30102_fifo_t;

max30102_fifo_t max30102_fifo_snapshot(uint8_t status, uint8_t write_ptr,
                                      uint8_t overflow, uint8_t read_ptr);
ppg_sample_t max30102_decode_sample(const uint8_t bytes[MAX30102_SAMPLE_BYTES]);

#endif
