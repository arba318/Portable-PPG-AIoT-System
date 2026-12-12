#ifndef PPG_OLED_H
#define PPG_OLED_H

#include "ppg_capture.h"

enum { PPG_OLED_WIDTH = 128, PPG_OLED_HEIGHT = 64 };

typedef struct {
    bool (*write)(void *context, const uint8_t *bytes, size_t length);
    void *context;
} ppg_oled_t;

typedef enum {
    PPG_OLED_CAPTURING,
    PPG_OLED_ACCEPTED,
    PPG_OLED_ADJUST_FINGER,
    PPG_OLED_SHADE_SENSOR,
    PPG_OLED_CHECK_SENSOR,
    PPG_OLED_RETRY,
    PPG_OLED_READY,
    PPG_OLED_CANCELLED,
} ppg_oled_screen_t;

bool ppg_oled_init(const ppg_oled_t *display);
bool ppg_oled_show(const ppg_oled_t *display, ppg_oled_screen_t screen);
ppg_oled_screen_t ppg_oled_result_screen(ppg_result_t result);

#endif
