#include "ppg_oled.h"

enum {
    OLED_PAGE_COUNT = PPG_OLED_HEIGHT / 8,
    OLED_COMMAND_STREAM = 0x00,
    OLED_DATA_STREAM = 0x40,
    OLED_TEXT_INSET = 8,
};

static const uint8_t glyphs[26][5] = {
    {0x7e, 0x11, 0x11, 0x11, 0x7e}, // A
    {0x7f, 0x49, 0x49, 0x49, 0x36}, // B
    {0x3e, 0x41, 0x41, 0x41, 0x22}, // C
    {0x7f, 0x41, 0x41, 0x22, 0x1c}, // D
    {0x7f, 0x49, 0x49, 0x49, 0x41}, // E
    {0x7f, 0x09, 0x09, 0x09, 0x01}, // F
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, // G
    {0x7f, 0x08, 0x08, 0x08, 0x7f}, // H
    {0x00, 0x41, 0x7f, 0x41, 0x00}, // I
    {0x20, 0x40, 0x41, 0x3f, 0x01}, // J
    {0x7f, 0x08, 0x14, 0x22, 0x41}, // K
    {0x7f, 0x40, 0x40, 0x40, 0x40}, // L
    {0x7f, 0x02, 0x04, 0x02, 0x7f}, // M
    {0x7f, 0x04, 0x08, 0x10, 0x7f}, // N
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, // O
    {0x7f, 0x09, 0x09, 0x09, 0x06}, // P
    {0x3e, 0x41, 0x51, 0x21, 0x5e}, // Q
    {0x7f, 0x09, 0x19, 0x29, 0x46}, // R
    {0x46, 0x49, 0x49, 0x49, 0x31}, // S
    {0x01, 0x01, 0x7f, 0x01, 0x01}, // T
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, // U
    {0x1f, 0x20, 0x40, 0x20, 0x1f}, // V
    {0x7f, 0x20, 0x18, 0x20, 0x7f}, // W
    {0x63, 0x14, 0x08, 0x14, 0x63}, // X
    {0x03, 0x04, 0x78, 0x04, 0x03}, // Y
    {0x61, 0x51, 0x49, 0x45, 0x43}, // Z
};

typedef struct {
    const char *status;
    const char *instruction;
} screen_copy_t;

static const screen_copy_t screen_copy[] = {
    [PPG_OLED_CAPTURING] = {"CAPTURING", "HOLD FINGER STILL"},
    [PPG_OLED_ACCEPTED] = {"WINDOW OK", "SAMPLES CAPTURED"},
    [PPG_OLED_ADJUST_FINGER] = {"RETRY", "ADJUST FINGER"},
    [PPG_OLED_SHADE_SENSOR] = {"RETRY", "SHADE SENSOR"},
    [PPG_OLED_CHECK_SENSOR] = {"SENSOR", "CHECK CONNECTION"},
    [PPG_OLED_RETRY] = {"RETRY", "NEXT WINDOW SOON"},
    [PPG_OLED_READY] = {"READY", "START IN DASHBOARD"},
    [PPG_OLED_CANCELLED] = {"CANCELLED", "START WHEN READY"},
};

static void draw_text(uint8_t *frame, size_t top, const char *text, size_t scale)
{
    size_t x = OLED_TEXT_INSET;
    while (*text && x + 5 * scale <= PPG_OLED_WIDTH - OLED_TEXT_INSET) {
        const char letter = *text++;
        if (letter >= 'A' && letter <= 'Z') {
            const uint8_t *glyph = glyphs[letter - 'A'];
            for (size_t col = 0; col < 5; ++col) {
                for (size_t row = 0; row < 7; ++row) {
                    if ((glyph[col] & (1u << row)) == 0) continue;
                    for (size_t dy = 0; dy < scale; ++dy) {
                        const size_t y = top + row * scale + dy;
                        for (size_t dx = 0; dx < scale; ++dx) {
                            frame[y / 8 * PPG_OLED_WIDTH + x + col * scale + dx] |= 1u << (y % 8);
                        }
                    }
                }
            }
        }
        x += 6 * scale;
    }
}

bool ppg_oled_init(const ppg_oled_t *display)
{
    const uint8_t setup[] = {
        OLED_COMMAND_STREAM,
        0xae,             // Display off while configuring
        0xd5, 0x80,       // Oscillator and divide ratio
        0xa8, 63,         // 64 multiplexed rows
        0xd3, 0, 0x40,    // Zero offset and start line
        0x8d, 0x14,       // Enable internal charge pump
        0x20, 0,          // Horizontal addressing
        0xa1, 0xc8,       // Segment and COM orientation
        0xda, 0x12,       // 128 × 64 COM pin configuration
        0x81, 0x7f,       // Contrast
        0xd9, 0xf1,       // Pre-charge with internal charge pump
        0xdb, 0x20,       // VCOMH deselect level
        0xa4, 0xa6, 0x2e, // RAM display, normal pixels, scrolling off
        0xaf,             // Display on
    };
    return display->write && display->write(display->context, setup, sizeof(setup));
}

bool ppg_oled_show(const ppg_oled_t *display, ppg_oled_screen_t screen)
{
    const uint8_t window[] = {OLED_COMMAND_STREAM, 0x21, 0, PPG_OLED_WIDTH - 1,
                              0x22, 0, OLED_PAGE_COUNT - 1};
    if (!display->write || !display->write(display->context, window, sizeof(window))) return false;

    uint8_t frame[PPG_OLED_WIDTH * OLED_PAGE_COUNT] = {0};
    const screen_copy_t copy = screen_copy[screen];
    draw_text(frame, 8, "PORTABLE PPG", 1);
    draw_text(frame, 23, copy.status, 2);
    draw_text(frame, 47, copy.instruction, 1);
    for (size_t page = 0; page < OLED_PAGE_COUNT; ++page) {
        uint8_t packet[1 + PPG_OLED_WIDTH] = {OLED_DATA_STREAM};
        for (size_t col = 0; col < PPG_OLED_WIDTH; ++col) {
            packet[col + 1] = frame[page * PPG_OLED_WIDTH + col];
        }
        if (!display->write(display->context, packet, sizeof(packet))) return false;
    }
    return true;
}

ppg_oled_screen_t ppg_oled_result_screen(ppg_result_t result)
{
    switch (result) {
        case PPG_ACCEPTED: return PPG_OLED_ACCEPTED;
        case PPG_CONTACT_LOST:
        case PPG_FLAT: return PPG_OLED_ADJUST_FINGER;
        case PPG_AMBIENT_OVERFLOW:
        case PPG_CLIPPED: return PPG_OLED_SHADE_SENSOR;
        case PPG_SENSOR_NOT_FOUND:
        case PPG_SENSOR_IO:
        case PPG_SENSOR_RESET: return PPG_OLED_CHECK_SENSOR;
        default: return PPG_OLED_RETRY;
    }
}
