#include "screen.h"
#include "test.h"

static struct screen_info usual(void) {
    struct screen_info i = {.offer = USB_OFFER_1A5, .ports_allowed = 5};
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        i.universe[p] = (uint16_t)(p + 1);
        i.port[p] = (struct dmx_output_status){.powered = true, .sending = true};
    }
    return i;
}

static char text[SCREEN_ROWS][SCREEN_COLUMNS + 1];

static void usb_mode(void) {
    struct screen_info i = usual();
    i.port[1].signal = SIGNAL_LIVE;
    i.port[2].signal = SIGNAL_HOLDING;
    screen_text(&i, text);
    CHECK(!strcmp(text[0], " IRIDIAN NODE     USB"));
    CHECK(!strcmp(text[1], "USB link to computer"));
    CHECK(!strcmp(text[2], "Power: USB 1.5 A"));
    CHECK(!strcmp(text[3], "1  U1      no data"));
    CHECK(!strcmp(text[4], "2  U2      live"));
    CHECK(!strcmp(text[5], "3  U3      holding"));
}

static void weak_supply(void) {
    struct screen_info i = usual();
    i.offer = USB_OFFER_DEFAULT;
    i.ports_allowed = 3;
    i.port[3].powered = i.port[4].powered = false;
    screen_text(&i, text);
    CHECK(!strcmp(text[2], "USB 0.5 A: 3/5 ports"));
    CHECK(!strcmp(text[6], "4  U4      off"));
}

static void ethernet_mode(void) {
    struct screen_info i = usual();
    i.ethernet_mode = true;
    i.poe = true;
    screen_text(&i, text);
    CHECK(!strcmp(text[0], " IRIDIAN NODE     ETH"));
    CHECK(!strcmp(text[1], "Ethernet chip error"));
    CHECK(!strcmp(text[2], "Power: PoE"));
    i.chip = true;
    screen_text(&i, text);
    CHECK(!strcmp(text[1], "No network cable"));
    i.link = true;
    screen_text(&i, text);
    CHECK(!strcmp(text[1], "Getting an address"));
    memcpy(i.ip, (uint8_t[]){192, 168, 100, 250}, 4);
    i.dhcp = true;
    screen_text(&i, text);
    CHECK(!strcmp(text[1], "192.168.100.250"));
    i.dhcp = false;
    memcpy(i.ip, (uint8_t[]){2, 123, 45, 67}, 4);
    screen_text(&i, text);
    CHECK(!strcmp(text[1], "2.123.45.67 *"));
}

// Nothing may run past the end of a line, whatever the numbers.
static void longest(void) {
    struct screen_info i = usual();
    i.ethernet_mode = i.chip = i.link = true;
    memset(i.ip, 255, 4);
    i.offer = USB_OFFER_DEFAULT;
    i.ports_allowed = 2;
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        i.universe[p] = 65535;
        i.port[p].signal = SIGNAL_BLACKOUT;
    }
    screen_text(&i, text);
    for (int r = 0; r < SCREEN_ROWS; r++) CHECK(strlen(text[r]) <= SCREEN_COLUMNS);
    CHECK(!strcmp(text[1], "255.255.255.255 *"));
    CHECK(!strcmp(text[3], "1  U65535  blackout"));
}

static void picture(void) {
    struct screen_info i = usual();
    uint8_t pic[SCREEN_BYTES];
    screen_render(&i, pic);
    // Line 3 starts with "1": columns 00 42 7F 40 00, after a 1 pixel margin.
    const uint8_t one[] = {0x00, 0x00, 0x42, 0x7F, 0x40, 0x00, 0x00};
    CHECK(!memcmp(pic + 3 * SCREEN_WIDTH, one, sizeof one));
    // The top line is light on dark: its left margin is all lit.
    CHECK_EQ(pic[0], 0xFF);
    // The bottom row of pixels of every text line stays dark, as a gap.
    for (int r = 1; r < SCREEN_ROWS; r++)
        for (int x = 0; x < SCREEN_WIDTH; x++) CHECK(!(pic[r * SCREEN_WIDTH + x] & 0x80));
}

int main(void) {
    RUN(usb_mode);
    RUN(weak_supply);
    RUN(ethernet_mode);
    RUN(longest);
    RUN(picture);
    return TEST_RESULT();
}
