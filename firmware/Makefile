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

SESSION_TEST := $(HOST_BUILD_DIR)/test_session
MODEL_TEST := $(HOST_BUILD_DIR)/test_model
CLOUD_TEST := $(HOST_BUILD_DIR)/test_cloud_protocol
REPLAY_LIB := $(HOST_BUILD_DIR)/replay.so
REPLAY_SOURCES := tools/replay_bridge.c src/ppg_session.c src/ppg_capture.c src/ppg_replay.c
HEADERS := $(wildcard src/*.h)

test: test-session

.PHONY: test-session replay
test-session: $(SESSION_TEST) $(MODEL_TEST) $(CLOUD_TEST) $(REPLAY_LIB)
	./$(SESSION_TEST)
	./$(MODEL_TEST)
	./$(CLOUD_TEST)
	python3 -B test/test_model_packing.py
	python3 -B test/test_saved_replay.py
	python3 -B test/test_dashboard.py

replay: $(REPLAY_LIB)
	python3 -B tools/replay_server.py

$(SESSION_TEST): test/test_session.c src/ppg_session.c src/ppg_capture.c $(HEADERS)
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(filter %.c,$^) -o $@

$(MODEL_TEST): test/test_model.c src/ppg_model.c src/ppg_replay.c $(HEADERS)
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(filter %.c,$^) -lm -o $@

$(CLOUD_TEST): test/test_cloud_protocol.c src/ppg_cloud_protocol.c src/ppg_cloud_protocol.h
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(filter %.c,$^) -o $@

$(REPLAY_LIB): $(REPLAY_SOURCES) $(HEADERS)
	mkdir -p $(HOST_BUILD_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror -shared -fPIC -Isrc $(REPLAY_SOURCES) -o $@
