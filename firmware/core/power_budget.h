// How many DMX ports the power source can feed. Each port draws about 90 mA
// from the 5 V rail as soon as it is on, so five are too many for a 0.5 A USB
// port.
#ifndef POWER_BUDGET_H
#define POWER_BUDGET_H

#include <stdbool.h>
#include <stdint.h>

#include "dmx.h"

// What the USB-C source offers.
enum usb_offer {
    USB_OFFER_DEFAULT,   // 0.5 A, or unknown
    USB_OFFER_1A5,
    USB_OFFER_3A,
};

// From the voltages on the two CC lines, in millivolts.
enum usb_offer usb_offer_from_cc(uint32_t cc1_mv, uint32_t cc2_mv);

int power_max_ports(bool poe, enum usb_offer offer, bool ethernet);

// A new USB offer must last this long. USB power messages travel on the same CC
// lines and can disturb a reading for a few milliseconds.
#define POWER_OFFER_STABLE_MS 50u
// Ports come on one at a time, to spread the inrush.
#define POWER_STEP_MS         100u
// After ports had to go off, so that a supply at its limit does not make the
// ports go on and off.
#define POWER_RECOVER_MS      1000u

struct power_budget {
    enum usb_offer offer;       // accepted
    enum usb_offer seen;        // last reading
    uint32_t seen_since_ms;
    int ports;                  // how many may be on now
    uint32_t wait_from_ms;
    uint32_t wait_ms;
};

void power_budget_init(struct power_budget *b, uint32_t now_ms);

// Call about every 10 ms with fresh readings. Returns how many ports may be on.
int power_budget_update(struct power_budget *b, bool poe, enum usb_offer seen,
                        bool ethernet, uint32_t now_ms);

#endif
