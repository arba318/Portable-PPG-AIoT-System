#include "ppg_session.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void ppg_session_init(ppg_session_t *session, uint32_t seed)
{
    *session = (ppg_session_t){.next_id = seed ? seed : 1, .quality = PPG_INCOMPLETE};
}

uint32_t ppg_session_start(ppg_session_t *session)
{
    if (session->phase == PPG_SESSION_CAPTURING || session->phase == PPG_SESSION_QUEUED) return 0;
    const uint32_t id = session->next_id;
    ppg_session_init(session, id + 1);
    session->id = id;
    session->phase = PPG_SESSION_QUEUED;
    return id;
}

uint32_t ppg_session_claim(ppg_session_t *session)
{
    if (session->phase != PPG_SESSION_QUEUED) return 0;
    session->phase = PPG_SESSION_CAPTURING;
    return session->id;
}

bool ppg_session_active(const ppg_session_t *session, uint32_t id)
{
    return id != 0 && session->id == id && session->phase == PPG_SESSION_CAPTURING;
}

bool ppg_session_sample(ppg_session_t *session, uint32_t id, ppg_sample_t sample)
{
    if (!ppg_session_active(session, id) || session->count >= PPG_WINDOW_SAMPLES ||
        sample.ir > PPG_ADC_MAX || sample.red > PPG_ADC_MAX) return false;
    if (session->count % PPG_LIVE_STRIDE == 0) session->live[session->live_count++] = sample.ir;
    ++session->count;
    return true;
}

bool ppg_session_finish(ppg_session_t *session, uint32_t id, ppg_result_t quality,
                        bool has_estimate, float sbp, float dbp)
{
    if (!ppg_session_active(session, id) ||
        (quality == PPG_ACCEPTED && session->count != PPG_WINDOW_SAMPLES)) return false;
    session->quality = quality;
    session->phase = quality == PPG_ACCEPTED ? PPG_SESSION_ACCEPTED : PPG_SESSION_REJECTED;
    session->has_estimate = quality == PPG_ACCEPTED && has_estimate &&
                            isfinite(sbp) && isfinite(dbp) && sbp > dbp && dbp > 0;
    if (session->has_estimate) {
        session->sbp = sbp;
        session->dbp = dbp;
    }
    return true;
}

bool ppg_session_cancel(ppg_session_t *session, uint32_t id)
{
    if (id == 0 || session->id != id ||
        (session->phase != PPG_SESSION_QUEUED && session->phase != PPG_SESSION_CAPTURING)) return false;
    session->phase = PPG_SESSION_CANCELLED;
    session->count = 0;
    session->live_count = 0;
    return true;
}

static bool append(char **cursor, size_t *remaining, const char *format, ...)
{
    va_list values;
    va_start(values, format);
    const int count = vsnprintf(*cursor, *remaining, format, values);
    va_end(values);
    if (count < 0 || (size_t)count >= *remaining) return false;
    *cursor += count;
    *remaining -= (size_t)count;
    return true;
}

bool ppg_session_json(const ppg_session_t *session, const char *source, char *json, size_t capacity)
{
    static const char *const phases[] = {"idle", "queued", "capturing", "accepted", "rejected", "cancelled"};
    const char *kind = strcmp(source, "replay") == 0 ? "replay" : "sensor";
    if (!append(&json, &capacity,
                "{\"session_id\":%" PRIu32 ",\"phase\":\"%s\",\"source\":\"%s\",\"quality\":\"%s\","
                "\"sample_count\":%zu,\"target_samples\":%d,\"waveform_hz\":%d,\"waveform\":[",
                session->id, phases[session->phase], kind, ppg_result_name(session->quality),
                session->count, PPG_WINDOW_SAMPLES, PPG_SAMPLE_RATE_HZ / PPG_LIVE_STRIDE)) return false;
    for (size_t i = 0; i < session->live_count; ++i) {
        if (!append(&json, &capacity, "%s%" PRIu32, i ? "," : "", session->live[i])) return false;
    }
    if (session->has_estimate) {
        return append(&json, &capacity, "],\"estimate\":{\"sbp\":%.1f,\"dbp\":%.1f}}",
                      (double)session->sbp, (double)session->dbp);
    }
    return append(&json, &capacity, "],\"estimate\":null}");
}
