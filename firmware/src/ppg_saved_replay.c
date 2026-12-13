#ifdef PPG_SAVED_REPLAY

#include "ppg_model.h"

#include <stdio.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#include <ppg_saved_fixture.h>

static float signal[PPG_WINDOW_SAMPLES];

static void run_saved_replay(void)
{
    for (size_t i = 0; i < sizeof saved_windows / sizeof saved_windows[0]; ++i) {
        float features[PPG_FEATURE_COUNT], sbp, dbp;
        memcpy(signal, saved_windows[i], sizeof signal);
#ifdef ESP_PLATFORM
        const int64_t start = esp_timer_get_time();
#endif
        const bool valid = ppg_features(signal, features);
        const bool predicted = valid && ppg_model_predict(&ppg_frozen_model, features, &sbp, &dbp);
#ifdef ESP_PLATFORM
        const long long elapsed = (long long)(esp_timer_get_time() - start);
        const size_t heap = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#endif
        printf("PPG_BENCH {\"suite\":\"%s\",\"id\":%zu,\"status\":\"%s\",\"features\":",
               saved_suite, i, predicted ? "accepted" : (valid ? "model_rejected" : "feature_rejected"));
        if (valid) {
            for (size_t j = 0; j < PPG_FEATURE_COUNT; ++j)
                printf("%c%.9g", j ? ',' : '[', (double)features[j]);
            printf("]");
        } else {
            printf("null");
        }
        if (predicted)
            printf(",\"bp\":[%.9g,%.9g]", (double)sbp, (double)dbp);
        else
            printf(",\"bp\":null");
#ifdef ESP_PLATFORM
        printf(",\"elapsed_us\":%lld,\"min_internal_heap_bytes\":%zu", elapsed, heap);
#endif
        printf("}\n");
    }
    printf("PPG_BENCH {\"suite\":\"%s\",\"complete\":%zu}\n",
           saved_suite, sizeof saved_windows / sizeof saved_windows[0]);
    fflush(stdout);
}

#ifdef ESP_PLATFORM
void app_main(void)
{
    // Give the serial monitor time to reconnect after reset.
    vTaskDelay(pdMS_TO_TICKS(1500));
    run_saved_replay();
}
#else
int main(void)
{
    run_saved_replay();
    return 0;
}
#endif

#else
// Keep the ordinary sensor and synthetic dashboard builds independent of the fixture.
typedef int ppg_saved_replay_disabled_t;
#endif
