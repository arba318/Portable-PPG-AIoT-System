#include "ppg_local.h"
#include "ppg_device.h"

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include <errno.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#ifdef CONFIG_PPG_USB_BENCH_MODE
esp_err_t ppg_local_start(void) { return ESP_ERR_NOT_SUPPORTED; }
bool ppg_local_station_online(void) { return false; }
#else
static const char *TAG = "ppg_wifi";
static char access_key[17];
static atomic_bool station_online;
extern const char dashboard_start[] asm("_binary_index_html_start");

static esp_err_t deny(httpd_req_t *request, const char *status, const char *message)
{
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, message);
}

static bool authorized(httpd_req_t *request)
{
    char supplied[sizeof(access_key)];
    if (httpd_req_get_hdr_value_str(request, "X-PPG-Key", supplied, sizeof(supplied)) == ESP_OK &&
        strcmp(supplied, access_key) == 0) return true;
    deny(request, "401 Unauthorized", "{\"error\":\"access_key\"}");
    return false;
}

static uint32_t request_id(httpd_req_t *request)
{
    char query[32], id_text[12];
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "id", id_text, sizeof(id_text)) != ESP_OK ||
        strspn(id_text, "0123456789") != strlen(id_text) || !id_text[0]) return 0;
    errno = 0;
    const unsigned long parsed = strtoul(id_text, NULL, 10);
    return errno || parsed > UINT32_MAX ? 0 : (uint32_t)parsed;
}

static esp_err_t dashboard(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    return httpd_resp_sendstr(request, dashboard_start);
}

static esp_err_t state(httpd_req_t *request)
{
    if (!authorized(request)) return ESP_OK;
    ppg_session_t snapshot;
    char json[PPG_SESSION_JSON_CAPACITY];
    ppg_device_snapshot(&snapshot);
    if (!ppg_session_json(&snapshot, ppg_device_source(), json, sizeof(json))) {
        return deny(request, "500 Internal Server Error", "{\"error\":\"encode\"}");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, json);
}

static esp_err_t start_capture(httpd_req_t *request)
{
    if (!authorized(request)) return ESP_OK;
    const uint32_t id = ppg_device_start();
    if (!id) return deny(request, "409 Conflict", "{\"error\":\"busy\"}");
    char json[48];
    snprintf(json, sizeof(json), "{\"session_id\":%" PRIu32 "}", id);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_status(request, "202 Accepted");
    return httpd_resp_sendstr(request, json);
}

static esp_err_t cancel_capture(httpd_req_t *request)
{
    if (!authorized(request)) return ESP_OK;
    const uint32_t id = request_id(request);
    if (!id) return deny(request, "400 Bad Request", "{\"error\":\"session_id\"}");
    if (!ppg_device_cancel(id)) return deny(request, "409 Conflict", "{\"error\":\"inactive\"}");
    httpd_resp_set_status(request, "204 No Content");
    return httpd_resp_send(request, NULL, 0);
}

static esp_err_t send_record(httpd_req_t *request)
{
    if (!authorized(request)) return ESP_OK;
    const uint32_t id = request_id(request);
    ppg_capture_t *capture = malloc(sizeof(*capture));
    if (!capture) return deny(request, "503 Service Unavailable", "{\"error\":\"memory\"}");
    ppg_record_metadata_t record;
    if (!id || !ppg_device_record(id, capture, &record)) {
        free(capture);
        return deny(request, "404 Not Found", "{\"error\":\"record_unavailable\"}");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=\"ppg-capture.json\"");
    char part[768];
    int used = snprintf(part, sizeof(part),
              "{\"schema_version\":1,\"session_id\":%" PRIu32 ",\"source\":\"%s\","
              "\"sample_count\":%zu,\"sample_period_us\":%d,\"first_sample_device_us\":%" PRId64
              ",\"observed_span_us\":%" PRId64 ",\"samples\":[",
              id, ppg_device_source(), capture->count, PPG_SAMPLE_PERIOD_US,
              record.first_sample_device_us, record.observed_span_us);
    esp_err_t result = ESP_OK;
    for (size_t i = 0; i < capture->count && result == ESP_OK; ++i) {
        if ((size_t)used > sizeof(part) - 32) {
            result = httpd_resp_send_chunk(request, part, used);
            used = 0;
        }
        const ppg_sample_t pair = capture->samples[i];
        used += snprintf(part + used, sizeof(part) - used, "%s[%" PRIu32 ",%" PRIu32 "]",
                         i ? "," : "", pair.red, pair.ir);
    }
    if (result == ESP_OK) result = httpd_resp_send_chunk(request, part, used);
    if (result == ESP_OK) result = httpd_resp_send_chunk(request, "]}", 2);
    if (result == ESP_OK) result = httpd_resp_send_chunk(request, NULL, 0);
    free(capture);
    return result;
}

bool ppg_local_station_online(void)
{
    return atomic_load(&station_online);
}

static void station_event(void *unused, esp_event_base_t category, int32_t event, void *data)
{
    (void)unused;
    if (category == IP_EVENT && event == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ip = data;
        atomic_store(&station_online, true);
        ESP_LOGI(TAG, "Local dashboard on LAN: http://" IPSTR, IP2STR(&ip->ip_info.ip));
    } else if (category == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED) {
        atomic_store(&station_online, false);
    }
}

static void station_reconnect(void *unused)
{
    (void)unused;
    for (;;) {
        if (!ppg_local_station_online()) esp_wifi_connect();
        vTaskDelay(pdMS_TO_TICKS(8000));
    }
}

#define RETURN_IF_ERROR(call) do { const esp_err_t error = (call); if (error != ESP_OK) return error; } while (0)

esp_err_t ppg_local_start(void)
{
    esp_err_t storage = nvs_flash_init();
    if (storage != ESP_OK) return storage;
    RETURN_IF_ERROR(esp_netif_init());
    RETURN_IF_ERROR(esp_event_loop_create_default());
    esp_netif_t *ap_interface = esp_netif_create_default_wifi_ap();
    esp_netif_create_default_wifi_sta();
    if (!ap_interface) return ESP_ERR_NO_MEM;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    RETURN_IF_ERROR(esp_wifi_init(&init));
    RETURN_IF_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    RETURN_IF_ERROR(esp_wifi_set_mode(WIFI_MODE_STA));
    RETURN_IF_ERROR(esp_wifi_start());

    uint32_t random[4];
    esp_fill_random(random, sizeof(random));
    snprintf(access_key, sizeof(access_key), "%08" PRIx32 "%08" PRIx32, random[0], random[1]);

    uint8_t mac[6];
    RETURN_IF_ERROR(esp_wifi_get_mac(WIFI_IF_STA, mac));
    wifi_config_t ap = {0};
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "Portable-PPG-%02X%02X", mac[4], mac[5]);
    snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%08" PRIx32 "%08" PRIx32,
             random[2], random[3]);
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.max_connection = 3;
    ap.ap.channel = 1;

    const char sta_ssid[] = CONFIG_PPG_STA_SSID;
    const char sta_pass[] = CONFIG_PPG_STA_PASSWORD;
    wifi_config_t station = {0};
    const bool use_sta = sta_ssid[0] && sizeof(sta_ssid) - 1 <= sizeof(station.sta.ssid) &&
                         sizeof(sta_pass) - 1 <= sizeof(station.sta.password);
    RETURN_IF_ERROR(esp_wifi_stop());
    RETURN_IF_ERROR(esp_wifi_set_mode(use_sta ? WIFI_MODE_APSTA : WIFI_MODE_AP));
    RETURN_IF_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap));
    if (use_sta) {
        memcpy(station.sta.ssid, sta_ssid, sizeof(sta_ssid) - 1);
        memcpy(station.sta.password, sta_pass, sizeof(sta_pass) - 1);
        station.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
        RETURN_IF_ERROR(esp_wifi_set_config(WIFI_IF_STA, &station));
        RETURN_IF_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, station_event, NULL));
        RETURN_IF_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, station_event, NULL));
    }
    RETURN_IF_ERROR(esp_wifi_start());
    if (use_sta) {
        if (xTaskCreate(station_reconnect, "ppg_sta", 3072, NULL, 3, NULL) != pdPASS) {
            ESP_LOGW(TAG, "Station reconnect unavailable. Continuing on the device access point.");
        }
    }

    httpd_handle_t server;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.stack_size = 8192;
    http.max_open_sockets = 4;
    http.recv_wait_timeout = 2;
    http.send_wait_timeout = 2;
    http.lru_purge_enable = true;
    RETURN_IF_ERROR(httpd_start(&server, &http));
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = dashboard},
        {.uri = "/api/state", .method = HTTP_GET, .handler = state},
        {.uri = "/api/start", .method = HTTP_POST, .handler = start_capture},
        {.uri = "/api/cancel", .method = HTTP_POST, .handler = cancel_capture},
        {.uri = "/api/record", .method = HTTP_GET, .handler = send_record},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
        const esp_err_t error = httpd_register_uri_handler(server, &routes[i]);
        if (error != ESP_OK) {
            httpd_stop(server);
            return error;
        }
    }
    esp_netif_ip_info_t address;
    RETURN_IF_ERROR(esp_netif_get_ip_info(ap_interface, &address));
    ESP_LOGI(TAG, "Join %s, then open http://" IPSTR, (const char *)ap.ap.ssid, IP2STR(&address.ip));
    ESP_LOGI(TAG, "Wi-Fi password: %s", (const char *)ap.ap.password);
    ESP_LOGI(TAG, "Dashboard key: %s", access_key);
    return ESP_OK;
}
#endif
