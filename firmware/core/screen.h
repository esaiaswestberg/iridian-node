// What the OLED shows: mode, network address, power, and one line per port.
// This part only decides the text and draws it into a picture; app/oled.c
// sends the picture to the display.
#ifndef SCREEN_H
#define SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#include "dmx.h"
#include "dmx_output.h"
#include "power_budget.h"

#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define SCREEN_ROWS    8     // text lines, 8 pixels each
#define SCREEN_COLUMNS 21    // characters per line, 6 pixels each
// One byte per 8 pixels down, 128 across, 8 rows: the SSD1306's own layout.
#define SCREEN_BYTES   (SCREEN_WIDTH * SCREEN_ROWS)

struct screen_info {
    bool ethernet_mode;
    bool poe;
    enum usb_offer offer;
    int ports_allowed;
    bool chip, link, dhcp;       // Ethernet chip answers, cable in, address from DHCP
    uint8_t ip[4];
    uint16_t universe[DMX_NUM_PORTS];
    struct dmx_output_status port[DMX_NUM_PORTS];
};

// The text, one string per line, each at most SCREEN_COLUMNS long.
void screen_text(const struct screen_info *info, char text[SCREEN_ROWS][SCREEN_COLUMNS + 1]);

// The picture. The top line is drawn light on dark.
void screen_render(const struct screen_info *info, uint8_t picture[SCREEN_BYTES]);

#endif
