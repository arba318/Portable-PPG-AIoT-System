#include "ppg_cloud.h"
#include "ppg_cloud_protocol.h"
#include "ppg_device.h"
#include "ppg_local.h"

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include <inttypes.h>
#include <string.h>
#include <time.h>

#ifndef CONFIG_PPG_USB_BENCH_MODE
static const char *TAG = "ppg_cloud";
static const char url[] = CONFIG_PPG_CLOUD_SYNC_URL;
static const char token[] = CONFIG_PPG_CLOUD_TOKEN;

typedef struct {
    char content[128];
    size_t size;
    bool invalid;
} cloud_reply_t;

static esp_err_t cloud_event(esp_http_client_event_t *event)
{
    cloud_reply_t *reply = event->user_data;
    if (event->event_id == HTTP_EVENT_ON_DATA) {
        const size_t size = (size_t)event->data_len;
        if (!size) return ESP_OK;
        if (size >= sizeof(reply->content) - reply->size || memchr(event->data, '\0', size)) {
            reply->invalid = true;
        } else {
            memcpy(reply->content + reply->size, event->data, size);
            reply->size += size;
            reply->content[reply->size] = '\0';
        }
    }
    return ESP_OK;
}

static void sync_task(void *unused)
{
    (void)unused;
    cloud_reply_t reply;
    uint32_t boot_id = esp_random();
    if (!boot_id) boot_id = 1;
    uint32_t acknowledged = 0, ack_session = 0;
    bool ack_applied = false;
    char authorization[sizeof(token) + 7];
    snprintf(authorization, sizeof(authorization), "Bearer %s", token);
    const esp_http_client_config_t settings = {
        .url = url, .method = HTTP_METHOD_POST, .timeout_ms = 3200,
        .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true,
        .event_handler = cloud_event, .user_data = &reply,
    };
    esp_http_client_handle_t client = esp_http_client_init(&settings);
    if (!client ||
        esp_http_client_set_header(client, "Content-Type", "application/json") != ESP_OK ||
        esp_http_client_set_header(client, "Authorization", authorization) != ESP_OK) {
        if (client) esp_http_client_cleanup(client);
        ESP_LOGW(TAG, "Unable to prepare remote sync. Local capture remains available.");
        vTaskDelete(NULL);
        return;
    }
    bool clock_started = false;
    for (;;) {
        if (ppg_local_station_online()) {
            if (!clock_started) {
                esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                clock_started = esp_netif_sntp_init(&config) == ESP_OK;
            }
            if (clock_started && time(NULL) >= 1700000000) {
                ppg_session_t snapshot;
                char state[PPG_SESSION_JSON_CAPACITY];
                char request[PPG_SESSION_JSON_CAPACITY + 192];
                ppg_device_snapshot(&snapshot);
                if (ppg_session_json(&snapshot, ppg_device_source(), state, sizeof(state))) {
                    const int length = snprintf(request, sizeof(request),
                        "{\"schema_version\":1,\"boot_id\":%" PRIu32 ",\"ack\":%" PRIu32
                        ",\"ack_applied\":%s,\"ack_session_id\":%" PRIu32 ",\"state\":%s}",
                        boot_id, acknowledged, ack_applied ? "true" : "false", ack_session, state);
                    reply = (cloud_reply_t){0};
                    if (length > 0 && (size_t)length < sizeof(request) &&
                        esp_http_client_set_post_field(client, request, length) == ESP_OK &&
                        esp_http_client_perform(client) == ESP_OK &&
                        esp_http_client_get_status_code(client) == 200 && !reply.invalid) {
                        ppg_cloud_command_t command;
                        if (ppg_cloud_parse(reply.content, boot_id, acknowledged, (uint64_t)time(NULL), &command)) {
                            acknowledged = command.sequence;
                            if (command.action == PPG_REMOTE_START) {
                                ack_session = ppg_device_start();
                                ack_applied = ack_session != 0;
                            } else {
                                ack_session = command.session_id;
                                ack_applied = ppg_device_cancel(ack_session);
                            }
                        }
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
}
#endif

void ppg_cloud_start(void)
{
#ifndef CONFIG_PPG_USB_BENCH_MODE
    // A replay build cannot upload synthetic results to the research endpoint.
    if (ppg_device_source()[0] == 'r' || strncmp(url, "https://", 8) != 0 ||
        strlen(token) < 16 || strpbrk(token, "\r\n") || !CONFIG_PPG_STA_SSID[0]) return;
    if (xTaskCreate(sync_task, "ppg_sync", 14336, NULL, 3, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Remote sync task unavailable. Local capture remains available.");
    }
#endif
}
