#include "power_budget.h"

// The USB Type-C specification gives a sink these ranges on the CC line:
// default 0.25-0.61 V, 1.5 A 0.70-1.16 V, 3 A 1.31-2.04 V. These limits are the
// middles of the gaps. Anything outside counts as the least.
enum usb_offer usb_offer_from_cc(uint32_t cc1_mv, uint32_t cc2_mv) {
    uint32_t mv = cc1_mv > cc2_mv ? cc1_mv : cc2_mv;
    if (mv < 660 || mv > 2200) return USB_OFFER_DEFAULT;
    return mv < 1230 ? USB_OFFER_1A5 : USB_OFFER_3A;
}

// Figures from docs/spec.md, at the 5 V rail. They are typical values, so a
// tenth of the supply is kept in reserve.
#define SUPPLY_DEFAULT_MA 450
#define BOARD_USB_MA      85
#define BOARD_ETHERNET_MA 175
#define PORT_MA           92

int power_max_ports(bool poe, enum usb_offer offer, bool ethernet) {
    if (poe || offer != USB_OFFER_DEFAULT) return DMX_NUM_PORTS;
    int board = ethernet ? BOARD_ETHERNET_MA : BOARD_USB_MA;
    return (SUPPLY_DEFAULT_MA - board) / PORT_MA;
}

void power_budget_init(struct power_budget *b, uint32_t now_ms) {
    *b = (struct power_budget){.seen_since_ms = now_ms, .wait_from_ms = now_ms};
}

int power_budget_update(struct power_budget *b, bool poe, enum usb_offer seen,
                        bool ethernet, uint32_t now_ms) {
    if (seen != b->seen) {
        b->seen = seen;
        b->seen_since_ms = now_ms;
    }
    if (now_ms - b->seen_since_ms >= POWER_OFFER_STABLE_MS) b->offer = seen;

    int max = power_max_ports(poe, b->offer, ethernet);
    if (b->ports > max) {
        b->ports = max;
        b->wait_from_ms = now_ms;
        b->wait_ms = POWER_RECOVER_MS;
    } else if (b->ports < max && now_ms - b->wait_from_ms >= b->wait_ms) {
        b->ports++;
        b->wait_from_ms = now_ms;
        b->wait_ms = POWER_STEP_MS;
    }
    return b->ports;
}
