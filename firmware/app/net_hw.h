// The board's Ethernet hardware, for net.c, and its MAC address.
#ifndef NET_HW_H
#define NET_HW_H

#include "net.h"

// The W5500 is held in reset.
void net_hw_init(void);

// From the EEPROM; if that does not answer, one made from the chip's ID.
void net_hw_mac(uint8_t mac[6]);

extern const struct net_hw net_hw;

#endif
