#include "max30102_fifo.h"

enum {
    STATUS_ALMOST_FULL = 1 << 7,
    STATUS_AMBIENT_OVERFLOW = 1 << 5,
    STATUS_POWER_READY = 1,
    POINTER_MASK = MAX30102_FIFO_DEPTH - 1,
};

max30102_fifo_t max30102_fifo_snapshot(uint8_t status, uint8_t write_ptr,
                                      uint8_t overflow, uint8_t read_ptr)
{
    const uint8_t lost = overflow & POINTER_MASK;
    const uint8_t unread = (write_ptr + MAX30102_FIFO_DEPTH - (read_ptr & POINTER_MASK)) & POINTER_MASK;
    if (lost != 0) return (max30102_fifo_t){MAX30102_FIFO_OVERFLOW, 0, lost};
    if ((status & STATUS_POWER_READY) != 0) return (max30102_fifo_t){MAX30102_FIFO_SENSOR_RESET, 0, 0};
    if ((status & STATUS_ALMOST_FULL) != 0 || unread >= MAX30102_FIFO_LIMIT) {
        return (max30102_fifo_t){MAX30102_FIFO_BACKLOG, 0, 0};
    }
    if ((status & STATUS_AMBIENT_OVERFLOW) != 0) {
        return (max30102_fifo_t){MAX30102_FIFO_AMBIENT_OVERFLOW, 0, 0};
    }
    return (max30102_fifo_t){MAX30102_FIFO_READY, unread, 0};
}

static uint32_t decode_channel(const uint8_t *bytes)
{
    return ((uint32_t)(bytes[0] & 0x03) << 16) | ((uint32_t)bytes[1] << 8) | bytes[2];
}

ppg_sample_t max30102_decode_sample(const uint8_t bytes[MAX30102_SAMPLE_BYTES])
{
    return (ppg_sample_t){.red = decode_channel(bytes), .ir = decode_channel(bytes + 3)};
}
