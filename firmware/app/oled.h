// The OLED: a 0.96 inch SSD1306 module, 128 x 64, on the I2C bus at 0x3C.
// The display is a plug-in part: it may be missing, or plugged in later.
#ifndef OLED_H
#define OLED_H

#include <stdbool.h>
#include <stdint.h>

#include "screen.h"

// Call once, after net_hw_init (which sets up the I2C bus).
void oled_init(void);

// Call often with the picture to show. Sends at most one changed text line per
// call (about 3 ms), so it never holds up the rest for long.
void oled_task(const uint8_t picture[SCREEN_BYTES], uint32_t now_ms);

// A display answers.
bool oled_present(void);

#endif
