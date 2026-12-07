// Power: port power switches, USB-C current offer, VBUS and PoE status.
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "bringup.h"

static bool port_on[NUM_PORTS];

void power_init(void) {
    // Port switches off. The board's pull-downs already hold them off;
    // driving low makes it explicit.
    for (int p = 0; p < NUM_PORTS; p++) {
        gpio_init(PIN_DMX_EN(p));
        gpio_put(PIN_DMX_EN(p), 0);
        gpio_set_dir(PIN_DMX_EN(p), GPIO_OUT);
    }
    gpio_init(PIN_POE_ACTIVE);    // 10 k pull-up on the board
    gpio_set_dir(PIN_POE_ACTIVE, GPIO_IN);

    adc_init();
    adc_gpio_init(PIN_CC1_SENSE);
    adc_gpio_init(PIN_CC2_SENSE);
    adc_gpio_init(PIN_VBUS_SENSE);
}

static float adc_volts(uint channel) {
    adc_select_input(channel);
    uint32_t sum = 0;
    for (int i = 0; i < 32; i++) sum += adc_read();
    return (float)sum / 32.0f * 3.3f / 4095.0f;
}

// USB Type-C sink thresholds on the CC line (vRd): default 0.25-0.61 V,
// 1.5 A 0.70-1.16 V, 3 A 1.31-2.04 V. The limits used here are the middles
// of the gaps between those ranges.
static const char *cc_offer(float v) {
    if (v < 0.20f) return "not connected";
    if (v < 0.66f) return "default USB current (0.5 A or 0.9 A)";
    if (v < 1.23f) return "1.5 A";
    return "3 A";
}

void power_report(void) {
    float cc1 = adc_volts(ADC_CC1);
    float cc2 = adc_volts(ADC_CC2);
    float vbus = adc_volts(ADC_VBUS) * 2.0f;
    float cc = cc1 > cc2 ? cc1 : cc2;

    printf("VBUS        %.2f V %s\n", vbus, vbus > 4.0f ? "(USB supply present)" : "(no USB supply)");
    printf("CC1         %.2f V\n", cc1);
    printf("CC2         %.2f V\n", cc2);
    printf("USB offer   %s\n", cc_offer(cc));
    printf("Power from  %s\n", gpio_get(PIN_POE_ACTIVE) ? "PoE" : "USB");
    printf("Ports on    ");
    for (int p = 0; p < NUM_PORTS; p++) printf("%d:%s ", p + 1, port_on[p] ? "on" : "off");
    printf("\n");
}

bool port_is_on(int port) { return port_on[port]; }

void port_power(int port, bool on) {
    if (on == port_on[port]) return;
    if (on) {
        gpio_put(PIN_DMX_EN(port), 1);
        sleep_ms(5);              // TPS22919 output rise is about 1 ms
        port_on[port] = true;
        dmx_port_idle(port, true);
    } else {
        // Release TX and DIR first, so the unpowered ADM2587E is not fed
        // through its input pins.
        dmx_port_idle(port, false);
        gpio_put(PIN_DMX_EN(port), 0);
        port_on[port] = false;
    }
}
