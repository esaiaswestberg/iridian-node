#include "oled.h"

#include <string.h>

#include "hardware/i2c.h"

#define OLED_ADDR      0x3C
#define I2C_TIMEOUT_US 10000
#define PROBE_MS       2000     // how often to look for a display that is not there
#define REFRESH_MS     10000    // how often to send everything again, in case the
                                // display lost power for a moment without our noticing

static bool present;
static uint8_t shown[SCREEN_BYTES];   // what the display has
static uint8_t stale;                 // one bit per text line: must be sent
static uint32_t probed_ms, refreshed_ms;
static bool probed;

static bool write(const uint8_t *buf, size_t len) {
    return i2c_write_timeout_us(i2c0, OLED_ADDR, buf, len, false, I2C_TIMEOUT_US) == (int)len;
}

// As in the SSD1306 datasheet's start-up example, for a 128 x 64 panel.
static bool start(void) {
    static const uint8_t setup[] = {
        0x00,          // commands follow
        0xAE,          // display off
        0xD5, 0x80,    // clock
        0xA8, 0x3F,    // 64 lines
        0xD3, 0x00,    // no vertical shift
        0x40,          // start at line 0
        0x8D, 0x14,    // charge pump on (the panel's voltage is made on the module)
        0x20, 0x02,    // page addressing
        0xA1, 0xC8,    // the right way up with the pins at the top
        0xDA, 0x12,    // panel wiring
        0x81, 0x7F,    // medium brightness
        0xD9, 0xF1,
        0xDB, 0x40,
        0xA4,          // show the memory
        0xA6,          // lit pixel = 1
        0xAF,          // display on
    };
    return write(setup, sizeof setup);
}

static bool send_row(int row, const uint8_t *pixels) {
    const uint8_t where[] = {0x00, (uint8_t)(0xB0 | row), 0x00, 0x10};   // row, column 0
    uint8_t data[1 + SCREEN_WIDTH] = {0x40};                              // pixels follow
    memcpy(data + 1, pixels, SCREEN_WIDTH);
    return write(where, sizeof where) && write(data, sizeof data);
}

void oled_init(void) {
    i2c_set_baudrate(i2c0, 400 * 1000);   // the display and the MAC chip both take 400 kHz
}

bool oled_present(void) { return present; }

void oled_task(const uint8_t picture[SCREEN_BYTES], uint32_t now_ms) {
    if (!present) {
        if (probed && now_ms - probed_ms < PROBE_MS) return;
        probed = true;
        probed_ms = now_ms;
        if (!start()) return;
        present = true;
        stale = 0xFF;
        refreshed_ms = now_ms;
    }
    if (now_ms - refreshed_ms >= REFRESH_MS) {
        refreshed_ms = now_ms;
        if (!start()) { present = false; return; }
        stale = 0xFF;
    }
    for (int row = 0; row < SCREEN_ROWS; row++) {
        const uint8_t *want = picture + row * SCREEN_WIDTH;
        uint8_t *have = shown + row * SCREEN_WIDTH;
        if (!(stale >> row & 1) && !memcmp(want, have, SCREEN_WIDTH)) continue;
        if (!send_row(row, want)) { present = false; return; }
        memcpy(have, want, SCREEN_WIDTH);
        stale &= (uint8_t)~(1u << row);
        return;   // one row per call
    }
}
