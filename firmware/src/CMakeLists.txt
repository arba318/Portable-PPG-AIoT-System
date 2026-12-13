idf_component_register(
    SRCS "main.c" "ppg_capture.c" "max30102_fifo.c" "ppg_record.c" "ppg_oled.c"
         "ppg_session.c" "ppg_device.c" "ppg_local.c" "ppg_replay.c" "ppg_model.c"
         "ppg_cloud.c" "ppg_cloud_protocol.c" "ppg_saved_replay.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "web/index.html"
    REQUIRES esp_driver_i2c esp_timer freertos esp_http_server esp_wifi esp_event
             esp_netif nvs_flash esp_hw_support esp_http_client mbedtls heap
)

if(PPG_SAVED_REPLAY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PPG_SAVED_REPLAY=1)
endif()
