#include "power_budget.h"
#include "test.h"

static void cc_voltages(void) {
    // The ends of the ranges in the USB Type-C specification.
    CHECK_EQ(usb_offer_from_cc(250, 0), USB_OFFER_DEFAULT);
    CHECK_EQ(usb_offer_from_cc(610, 0), USB_OFFER_DEFAULT);
    CHECK_EQ(usb_offer_from_cc(700, 0), USB_OFFER_1A5);
    CHECK_EQ(usb_offer_from_cc(0, 1160), USB_OFFER_1A5);   // plug the other way up
    CHECK_EQ(usb_offer_from_cc(0, 1310), USB_OFFER_3A);
    CHECK_EQ(usb_offer_from_cc(2040, 0), USB_OFFER_3A);
    CHECK_EQ(usb_offer_from_cc(0, 0), USB_OFFER_DEFAULT);
    CHECK_EQ(usb_offer_from_cc(3300, 0), USB_OFFER_DEFAULT);   // makes no sense
}

static void limits(void) {
    for (int eth = 0; eth < 2; eth++) {
        CHECK_EQ(power_max_ports(true, USB_OFFER_DEFAULT, eth), 5);
        CHECK_EQ(power_max_ports(false, USB_OFFER_1A5, eth), 5);
        CHECK_EQ(power_max_ports(false, USB_OFFER_3A, eth), 5);
    }
    CHECK_EQ(power_max_ports(false, USB_OFFER_DEFAULT, false), 3);
    CHECK_EQ(power_max_ports(false, USB_OFFER_DEFAULT, true), 2);
}

static struct power_budget b;
static uint32_t now;

// Runs for ms with the same readings; returns the ports allowed at the end.
static int run(uint32_t ms, bool poe, enum usb_offer offer) {
    int n = b.ports;
    for (uint32_t end = now + ms; now != end; now += 10) {
        int next = power_budget_update(&b, poe, offer, false, now);
        CHECK(next <= n + 1);   // never more than one port at a time
        n = next;
    }
    return n;
}

static void start(uint32_t at) {
    now = at;
    power_budget_init(&b, now);
}

static void weak_source(void) {
    start(0);
    CHECK_EQ(run(10000, false, USB_OFFER_DEFAULT), 3);
}

static void strong_source(void) {
    start(0);
    CHECK(run(100, false, USB_OFFER_3A) < 3);   // one by one
    CHECK_EQ(run(1000, false, USB_OFFER_3A), 5);
}

static void short_disturbance_is_ignored(void) {
    start(0);
    run(2000, false, USB_OFFER_3A);
    for (int i = 0; i < 20; i++) {
        CHECK_EQ(run(40, false, USB_OFFER_DEFAULT), 5);
        CHECK_EQ(run(10, false, USB_OFFER_3A), 5);
    }
}

static void offer_drops(void) {
    start(0);
    run(2000, false, USB_OFFER_1A5);
    CHECK_EQ(run(70, false, USB_OFFER_DEFAULT), 3);
    CHECK_EQ(run(900, false, USB_OFFER_1A5), 3);   // waits before trying again
    CHECK_EQ(run(1000, false, USB_OFFER_1A5), 5);
}

static void poe_unplugged(void) {
    start(0);
    CHECK_EQ(run(2000, true, USB_OFFER_DEFAULT), 5);
    CHECK_EQ(run(10, false, USB_OFFER_DEFAULT), 3);   // at once
}

static void clock_wraps(void) {
    start(UINT32_MAX - 500);
    CHECK_EQ(run(2000, true, USB_OFFER_DEFAULT), 5);
}

int main(void) {
    RUN(cc_voltages);
    RUN(limits);
    RUN(weak_source);
    RUN(strong_source);
    RUN(short_disturbance_is_ignored);
    RUN(offer_drops);
    RUN(poe_unplugged);
    RUN(clock_wraps);
    return TEST_RESULT();
}
