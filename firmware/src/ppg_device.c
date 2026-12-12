#include "ppg_device.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

static SemaphoreHandle_t lock;
static ppg_session_t session;
static ppg_capture_t accepted;
static ppg_record_metadata_t metadata;

bool ppg_device_init(uint32_t seed)
{
    lock = xSemaphoreCreateMutex();
    ppg_session_init(&session, seed);
    return lock != NULL;
}

uint32_t ppg_device_start(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t id = ppg_session_start(&session);
    xSemaphoreGive(lock);
    return id;
}

uint32_t ppg_device_claim(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t id = ppg_session_claim(&session);
    xSemaphoreGive(lock);
    return id;
}

bool ppg_device_cancel(uint32_t id)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool cancelled = ppg_session_cancel(&session, id);
    xSemaphoreGive(lock);
    return cancelled;
}

uint32_t ppg_device_active_id(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t id = session.phase == PPG_SESSION_CAPTURING ? session.id : 0;
    xSemaphoreGive(lock);
    return id;
}

bool ppg_device_sample(uint32_t id, ppg_sample_t sample)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool saved = ppg_session_sample(&session, id, sample);
    xSemaphoreGive(lock);
    return saved;
}

bool ppg_device_finish(uint32_t id, const ppg_capture_t *capture,
                       const ppg_record_metadata_t *record, bool has_estimate, float sbp, float dbp)
{
    const ppg_result_t quality = ppg_capture_result(capture);
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool finished = ppg_session_finish(&session, id, quality, has_estimate, sbp, dbp);
    if (finished && quality == PPG_ACCEPTED) {
        accepted = *capture;
        metadata = *record;
    }
    xSemaphoreGive(lock);
    return finished;
}

void ppg_device_snapshot(ppg_session_t *snapshot)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *snapshot = session;
    xSemaphoreGive(lock);
}

bool ppg_device_record(uint32_t id, ppg_capture_t *capture, ppg_record_metadata_t *record)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool available = session.phase == PPG_SESSION_ACCEPTED && session.id == id;
    if (available) {
        *capture = accepted;
        *record = metadata;
    }
    xSemaphoreGive(lock);
    return available;
}

const char *ppg_device_source(void)
{
#if defined(CONFIG_PPG_REPLAY_SOURCE) || defined(PPG_CAPTURE_REPLAY)
    return "replay";
#else
    return "sensor";
#endif
}
