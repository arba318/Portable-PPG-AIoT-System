#ifndef PPG_DEVICE_H
#define PPG_DEVICE_H

#include "ppg_record.h"
#include "ppg_session.h"

bool ppg_device_init(uint32_t seed);
uint32_t ppg_device_start(void);
uint32_t ppg_device_claim(void);
bool ppg_device_cancel(uint32_t id);
uint32_t ppg_device_active_id(void);
bool ppg_device_sample(uint32_t id, ppg_sample_t sample);
bool ppg_device_finish(uint32_t id, const ppg_capture_t *capture,
                       const ppg_record_metadata_t *record, bool has_estimate, float sbp, float dbp);
void ppg_device_snapshot(ppg_session_t *snapshot);
bool ppg_device_record(uint32_t id, ppg_capture_t *capture, ppg_record_metadata_t *record);
const char *ppg_device_source(void);

#endif
