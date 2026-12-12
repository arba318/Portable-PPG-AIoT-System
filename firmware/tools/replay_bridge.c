#include "ppg_replay.h"
#include "ppg_session.h"

static ppg_session_t session;
static ppg_capture_t capture;

void replay_init(uint32_t seed)
{
    ppg_session_init(&session, seed);
}

uint32_t replay_start(void)
{
    const uint32_t id = ppg_session_start(&session);
    if (id) {
        ppg_capture_reset(&capture);
        ppg_session_claim(&session);
    }
    return id;
}

bool replay_cancel(uint32_t id)
{
    return ppg_session_cancel(&session, id);
}

void replay_progress(size_t target)
{
    if (session.phase != PPG_SESSION_CAPTURING) return;
    if (target > PPG_WINDOW_SAMPLES) target = PPG_WINDOW_SAMPLES;
    while (capture.count < target) {
        const ppg_sample_t sample = ppg_replay_sample(capture.count);
        if (!ppg_capture_push(&capture, capture.count, sample) ||
            !ppg_session_sample(&session, session.id, sample)) break;
    }
    if (capture.count == PPG_WINDOW_SAMPLES) {
        ppg_session_finish(&session, session.id, ppg_capture_result(&capture), false, 0, 0);
    }
}

bool replay_json(char *buffer, size_t size)
{
    return ppg_session_json(&session, "replay", buffer, size);
}
