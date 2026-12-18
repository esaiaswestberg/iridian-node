// Shared declarations for the bring-up firmware.
#ifndef BRINGUP_H
#define BRINGUP_H

#include <stdbool.h>
#include <stdint.h>
#include "pins.h"

// board.c
void board_init(void);
void led_set(int port, bool on);
bool mode_is_ethernet(void);

// power.c
void power_init(void);
void power_report(void);
void port_power(int port, bool on);
bool port_is_on(int port);

// dmx.c
void dmx_init(void);
void dmx_port_idle(int port, bool powered);
void dmx_send_frames(int port, uint8_t level, int frames);
void dmx_listen(int port, int ms);
void dmx_hold(int port, bool high, int ms);

// eth.c
void eth_test(void);

// i2c_bus.c
void i2c_bus_init(void);
void i2c_scan(void);
void i2c_read_mac(void);
void oled_all_on(bool on);

#endif
