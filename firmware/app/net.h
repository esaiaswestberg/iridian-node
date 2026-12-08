// Networking: joins the W5500, the lwIP library and the lighting node. Uses no
// Pico SDK, so the tests can run it on the computer.
#ifndef NET_H
#define NET_H

#include <stdbool.h>
#include <stdint.h>

#include "node.h"
#include "w5500.h"

struct net_hw {
    struct w5500_bus bus;
    void (*reset)(bool held);   // the W5500's reset pin
};

struct net_status {
    bool chip;       // the W5500 answers
    bool link;       // cable connected
    bool dhcp;       // the address came from DHCP
    uint8_t ip[4];
    uint32_t received, skipped, sent, errors;   // frames
};

// Call once, after node_init. The chip stays in reset until net_poll enables it.
void net_init(const struct net_hw *hw, struct node *node);

// Call all the time.
void net_poll(bool enabled, uint32_t now_ms);

struct net_status net_status(void);

// For struct node_io.
void net_send(const uint8_t ip[4], const uint8_t *buf, size_t len);
void net_universe(int port, uint16_t universe);

#endif
