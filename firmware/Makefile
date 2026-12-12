CC ?= cc
HOST_BUILD_DIR := .host-build
HOST_CFLAGS := -std=c11 -Wall -Wextra -Werror -pedantic -g -fsanitize=address,undefined
HOST_TEST := $(HOST_BUILD_DIR)/test_capture
OLED_TEST := $(HOST_BUILD_DIR)/test_oled
HOST_SOURCES := test/test_capture.c src/ppg_capture.c src/max30102_fifo.c src/ppg_record.c
HOST_HEADERS := src/ppg_capture.h src/max30102_fifo.h src/ppg_record.h

.PHONY: test
test: $(HOST_TEST) $(OLED_TEST)
	./$(HOST_TEST)
	./$(OLED_TEST)
	python3 test/check_serial_records.py ./$(HOST_TEST)

$(HOST_TEST): $(HOST_SOURCES) $(HOST_HEADERS)
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(HOST_SOURCES) -o $@

$(OLED_TEST): test/test_oled.c src/ppg_oled.c src/ppg_oled.h src/ppg_capture.h
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc test/test_oled.c src/ppg_oled.c -o $@
