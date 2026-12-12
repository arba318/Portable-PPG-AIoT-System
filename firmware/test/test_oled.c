#include "ppg_oled.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    size_t writes;
    size_t fail_on;
    size_t data_writes;
    uint8_t frame[PPG_OLED_WIDTH * PPG_OLED_HEIGHT / 8];
} fake_bus_t;

static bool write_display(void *context, const uint8_t *bytes, size_t length)
{
    fake_bus_t *bus = context;
    ++bus->writes;
    if (bus->writes == bus->fail_on) return false;
    if (bytes[0] == 0x40) {
        assert(length == PPG_OLED_WIDTH + 1);
        assert(bus->data_writes < PPG_OLED_HEIGHT / 8);
        memcpy(bus->frame + bus->data_writes++ * PPG_OLED_WIDTH, bytes + 1, length - 1);
    } else {
        assert(bytes[0] == 0x00);
        if (bus->writes == 1 && length == 7) {
            const uint8_t window[] = {0x00, 0x21, 0, 127, 0x22, 0, 7};
            assert(memcmp(bytes, window, sizeof(window)) == 0);
        }
    }
    return true;
}

int main(void)
{
    const ppg_oled_t unconnected = {0};
    assert(!ppg_oled_init(&unconnected));
    assert(!ppg_oled_show(&unconnected, PPG_OLED_CAPTURING));

    fake_bus_t bus = {0};
    const ppg_oled_t display = {.write = write_display, .context = &bus};
    assert(ppg_oled_init(&display));
    assert(bus.writes == 1);
    bus = (fake_bus_t){0};
    assert(ppg_oled_show(&display, PPG_OLED_CAPTURING));
    assert(bus.data_writes == 8 && bus.writes == 9);
    uint8_t capturing[sizeof(bus.frame)];
    memcpy(capturing, bus.frame, sizeof(capturing));

    const ppg_oled_screen_t screens[] = {
        PPG_OLED_ACCEPTED, PPG_OLED_ADJUST_FINGER, PPG_OLED_SHADE_SENSOR,
        PPG_OLED_CHECK_SENSOR, PPG_OLED_RETRY, PPG_OLED_READY, PPG_OLED_CANCELLED,
    };
    for (size_t i = 0; i < sizeof(screens) / sizeof(screens[0]); ++i) {
        bus = (fake_bus_t){0};
        assert(ppg_oled_show(&display, screens[i]));
        assert(bus.data_writes == 8);
        assert(memcmp(capturing, bus.frame, sizeof(capturing)) != 0);
        assert(bus.frame[PPG_OLED_WIDTH + 8] != 0);
        for (size_t page = 0; page < 8; ++page) {
            assert(bus.frame[page * PPG_OLED_WIDTH] == 0);
            assert(bus.frame[(page + 1) * PPG_OLED_WIDTH - 1] == 0);
        }
    }
    bus = (fake_bus_t){.fail_on = 4};
    assert(!ppg_oled_show(&display, PPG_OLED_CAPTURING));
    assert(bus.writes == 4 && bus.data_writes == 2);
    assert(ppg_oled_result_screen(PPG_CONTACT_LOST) == PPG_OLED_ADJUST_FINGER);
    assert(ppg_oled_result_screen(PPG_AMBIENT_OVERFLOW) == PPG_OLED_SHADE_SENSOR);
    assert(ppg_oled_result_screen(PPG_SENSOR_IO) == PPG_OLED_CHECK_SENSOR);
    assert(ppg_oled_result_screen(PPG_CAPTURE_TIMING) == PPG_OLED_RETRY);
    assert(ppg_oled_result_screen(PPG_ACCEPTED) == PPG_OLED_ACCEPTED);
    puts("SSD1306 display tests passed.");
}
