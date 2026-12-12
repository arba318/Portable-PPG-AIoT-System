idf_component_register(
    SRCS "main.c" "ppg_capture.c" "max30102_fifo.c" "ppg_record.c" "ppg_oled.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_timer freertos
)
