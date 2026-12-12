#include "max30102_fifo.h"
#include "ppg_capture.h"
#include "ppg_record.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                               \
    do {                                                                               \
        if (!(condition)) {                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);             \
            exit(EXIT_FAILURE);                                                        \
        }                                                                              \
    } while (0)

static ppg_capture_t capture;

static ppg_sample_t waveform(size_t index)
{
    const uint32_t phase = (uint32_t)(index % 80);
    const uint32_t pulse = phase <= 40 ? phase : 80 - phase;
    return (ppg_sample_t){.red = 18000 + 5 * pulse, .ir = 25000 + 8 * pulse};
}

static void add_samples(size_t count)
{
    for (size_t index = 0; index < count; ++index) {
        CHECK(ppg_capture_push(&capture, index, waveform(index)));
    }
}

static void test_clean_window(void)
{
    ppg_capture_reset(&capture);
    add_samples(PPG_WINDOW_SAMPLES - 1);
    CHECK(ppg_capture_result(&capture) == PPG_INCOMPLETE);
    CHECK(ppg_capture_push(&capture, PPG_WINDOW_SAMPLES - 1, waveform(PPG_WINDOW_SAMPLES - 1)));
    CHECK(ppg_capture_result(&capture) == PPG_ACCEPTED);
    CHECK(capture.count == 1000);
    CHECK(PPG_SAMPLE_PERIOD_US == 10000);
    CHECK(capture.samples[42].red == waveform(42).red);
    CHECK(capture.samples[42].ir == waveform(42).ir);
    CHECK(!ppg_capture_push(&capture, PPG_WINDOW_SAMPLES, waveform(0)));
    CHECK(ppg_capture_result(&capture) == PPG_ACCEPTED);
    ppg_capture_reset(&capture);
    CHECK(capture.count == 0);
    CHECK(ppg_capture_result(&capture) == PPG_INCOMPLETE);
}

static void test_bad_windows(void)
{
    ppg_capture_reset(&capture);
    add_samples(10);
    CHECK(!ppg_capture_push(&capture, 11, waveform(11)));
    CHECK(ppg_capture_result(&capture) == PPG_SAMPLE_SEQUENCE);
    CHECK(!ppg_capture_push(&capture, 10, waveform(10)));

    ppg_capture_reset(&capture);
    add_samples(10);
    CHECK(!ppg_capture_push(&capture, 9, waveform(9)));
    CHECK(ppg_capture_result(&capture) == PPG_SAMPLE_SEQUENCE);

    const ppg_result_t expected[] = {PPG_CONTACT_LOST, PPG_CLIPPED, PPG_FLAT};
    const ppg_sample_t replacements[] = {{.red = 0, .ir = 0},
                                          {.red = 262143, .ir = 260000},
                                          {.red = 18000, .ir = 25000}};
    for (size_t scenario = 0; scenario < sizeof(expected) / sizeof(*expected); ++scenario) {
        ppg_capture_reset(&capture);
        for (size_t index = 0; index < PPG_WINDOW_SAMPLES; ++index) {
            const ppg_sample_t sample = scenario == 2 || index == 50
                                            ? replacements[scenario]
                                            : waveform(index);
            CHECK(ppg_capture_push(&capture, index, sample));
        }
        CHECK(ppg_capture_result(&capture) == expected[scenario]);
    }

    ppg_capture_reset(&capture);
    add_samples(10);
    ppg_capture_mark_fault(&capture, PPG_SENSOR_IO);
    ppg_capture_mark_fault(&capture, PPG_CAPTURE_TIMING);
    CHECK(ppg_capture_result(&capture) == PPG_SENSOR_IO);
    CHECK(!ppg_capture_push(&capture, 10, waveform(10)));

    ppg_capture_reset(&capture);
    add_samples(10);
    CHECK(!ppg_capture_push(&capture, 10, (ppg_sample_t){.red = 262144, .ir = 20000}));
    CHECK(ppg_capture_result(&capture) == PPG_INVALID_ADC);
}

static void test_fifo(void)
{
    max30102_fifo_t fifo = max30102_fifo_snapshot(0, 3, 0, 30);
    CHECK(fifo.state == MAX30102_FIFO_READY && fifo.unread == 5 && fifo.lost_lower_bound == 0);

    fifo = max30102_fifo_snapshot(0, 7, 0, 7);
    CHECK(fifo.state == MAX30102_FIFO_READY && fifo.unread == 0);

    fifo = max30102_fifo_snapshot(0, 7, 31, 7);
    CHECK(fifo.state == MAX30102_FIFO_OVERFLOW && fifo.lost_lower_bound == 31);

    fifo = max30102_fifo_snapshot(0x80, 7, 0, 7);
    CHECK(fifo.state == MAX30102_FIFO_BACKLOG && fifo.lost_lower_bound == 0);

    fifo = max30102_fifo_snapshot(0x20, 4, 0, 0);
    CHECK(fifo.state == MAX30102_FIFO_AMBIENT_OVERFLOW);

    fifo = max30102_fifo_snapshot(0, 24, 0, 0);
    CHECK(fifo.state == MAX30102_FIFO_BACKLOG);

    const uint8_t packed[] = {0xfe, 0xab, 0xcd, 0xfd, 0x12, 0x34};
    const ppg_sample_t sample = max30102_decode_sample(packed);
    CHECK(sample.red == 0x2abcd && sample.ir == 0x11234);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--fixture") == 0) {
        ppg_capture_reset(&capture);
        add_samples(PPG_WINDOW_SAMPLES);
        ppg_record_write(stdout, 1, &capture, &(ppg_record_metadata_t){.first_sample_device_us = 500000,
                                                                      .observed_span_us = 9990000});
        ppg_capture_reset(&capture);
        add_samples(10);
        ppg_capture_mark_fault(&capture, PPG_FIFO_OVERFLOW);
        ppg_record_write(stdout, 2, &capture, &(ppg_record_metadata_t){.lost_samples_lower_bound = 31});
        return EXIT_SUCCESS;
    }
    test_clean_window();
    test_bad_windows();
    test_fifo();
    puts("PPG capture and MAX30102 FIFO tests passed.");
    return EXIT_SUCCESS;
}
