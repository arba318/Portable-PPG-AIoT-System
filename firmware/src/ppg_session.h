#ifndef PPG_SESSION_H
#define PPG_SESSION_H

#include "ppg_capture.h"

enum {
    PPG_LIVE_STRIDE = 4,
    PPG_LIVE_SAMPLES = PPG_WINDOW_SAMPLES / PPG_LIVE_STRIDE,
    PPG_SESSION_JSON_CAPACITY = 2304,
};

typedef enum {
    PPG_SESSION_IDLE, PPG_SESSION_QUEUED, PPG_SESSION_CAPTURING, PPG_SESSION_ACCEPTED,
    PPG_SESSION_REJECTED, PPG_SESSION_CANCELLED,
} ppg_session_phase_t;

typedef struct {
    uint32_t next_id;
    uint32_t id;
    ppg_session_phase_t phase;
    ppg_result_t quality;
    size_t count;
    size_t live_count;
    uint32_t live[PPG_LIVE_SAMPLES];
    bool has_estimate;
    float sbp;
    float dbp;
} ppg_session_t;

void ppg_session_init(ppg_session_t *session, uint32_t seed);
uint32_t ppg_session_start(ppg_session_t *session);
uint32_t ppg_session_claim(ppg_session_t *session);
bool ppg_session_active(const ppg_session_t *session, uint32_t id);
bool ppg_session_sample(ppg_session_t *session, uint32_t id, ppg_sample_t sample);
bool ppg_session_finish(ppg_session_t *session, uint32_t id, ppg_result_t quality,
                        bool has_estimate, float sbp, float dbp);
bool ppg_session_cancel(ppg_session_t *session, uint32_t id);
bool ppg_session_json(const ppg_session_t *session, const char *source, char *json, size_t capacity);

#endif
