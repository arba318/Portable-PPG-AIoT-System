#ifndef PPG_RECORD_H
#define PPG_RECORD_H

#include "ppg_capture.h"

#include <stdio.h>

typedef struct {
    int64_t first_sample_device_us;
    int64_t observed_span_us;
    unsigned int lost_samples_lower_bound;
    bool synthetic;
} ppg_record_metadata_t;

void ppg_record_write(FILE *output, uint32_t window_id, const ppg_capture_t *capture,
                      const ppg_record_metadata_t *metadata);

#endif
