#include "ppg_session.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    ppg_session_t session;
    ppg_session_init(&session, UINT32_MAX);
    assert(session.phase == PPG_SESSION_IDLE && session.id == 0);
    uint32_t first = ppg_session_start(&session);
    assert(first == UINT32_MAX && ppg_session_start(&session) == 0);
    assert(session.phase == PPG_SESSION_QUEUED);
    assert(!ppg_session_sample(&session, first, (ppg_sample_t){0}));
    assert(ppg_session_claim(&session) == first && ppg_session_claim(&session) == 0);
    assert(!ppg_session_cancel(&session, first - 1));
    for (size_t i = 0; i < PPG_WINDOW_SAMPLES; ++i) {
        assert(ppg_session_sample(&session, first, (ppg_sample_t){18000, 25000 + i}));
    }
    assert(session.live_count == 250 && session.count == 1000);
    assert(session.live[0] == 25000 && session.live[249] == 25996);
    assert(!ppg_session_sample(&session, first, (ppg_sample_t){0}));
    assert(ppg_session_finish(&session, first, PPG_ACCEPTED, false, 0, 0));
    assert(session.phase == PPG_SESSION_ACCEPTED && !session.has_estimate);
    char json[PPG_SESSION_JSON_CAPACITY];
    assert(ppg_session_json(&session, "sensor", json, sizeof(json)));
    assert(strstr(json, "\"phase\":\"accepted\"") && strstr(json, "\"estimate\":null"));
    assert(!ppg_session_json(&session, "sensor", json, 4));
    uint32_t second = ppg_session_start(&session);
    assert(second == 1 && session.count == 0 && session.live_count == 0);
    assert(ppg_session_cancel(&session, second) && session.phase == PPG_SESSION_CANCELLED);
    uint32_t third = ppg_session_start(&session);
    assert(third == 2 && !ppg_session_finish(&session, second, PPG_ACCEPTED, true, 120, 80));
    assert(ppg_session_claim(&session) == third);
    assert(!ppg_session_sample(&session, second, (ppg_sample_t){0}));
    assert(!ppg_session_finish(&session, third, PPG_ACCEPTED, true, 120, 80));
    assert(ppg_session_sample(&session, third, (ppg_sample_t){0}));
    assert(ppg_session_finish(&session, third, PPG_CONTACT_LOST, true, 120, 80));
    assert(session.phase == PPG_SESSION_REJECTED && !session.has_estimate);
    puts("Session state, waveform and JSON tests passed.");
}
