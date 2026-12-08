// WIZnet W5500 Ethernet chip, used as a plain network card: it passes whole
// Ethernet frames (MACRAW mode) and the lwIP library does the rest.
#ifndef W5500_H
#define W5500_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W5500_MAX_FRAME  1514
#define W5500_MAX_GROUPS 8

// One SPI transfer: the address, the control byte, then the data.
struct w5500_bus {
    void (*read)(uint16_t addr, uint8_t control, uint8_t *buf, size_t len);
    void (*write)(uint16_t addr, uint8_t control, const uint8_t *buf, size_t len);
};

struct w5500 {
    const struct w5500_bus *bus;
    uint8_t mac[6];
    uint8_t group[W5500_MAX_GROUPS][6];   // multicast addresses to receive
    uint8_t groups;
    uint32_t received, skipped, sent, errors;
};

void w5500_init(struct w5500 *w, const struct w5500_bus *bus, const uint8_t mac[6]);

// Sets the chip up after a reset. False if it does not answer as it should.
bool w5500_start(struct w5500 *w);

// False if the chip has lost its settings and needs a reset.
bool w5500_healthy(struct w5500 *w);

bool w5500_link(struct w5500 *w);

// Adds or removes a multicast address. False if there is no room.
bool w5500_group(struct w5500 *w, const uint8_t mac[6], bool add);

// Takes the next frame. Returns its length, 0 if there is none, or -1 if there
// was one that is not for us (call again). buf holds W5500_MAX_FRAME bytes.
int w5500_receive(struct w5500 *w, uint8_t *buf);

// Sends a frame. False if it could not be sent.
bool w5500_send(struct w5500 *w, const uint8_t *frame, size_t len);

#endif
