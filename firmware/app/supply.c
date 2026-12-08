#include "supply.h"

#include "hardware/adc.h"
#include "pico/stdlib.h"

#include "pins.h"

void supply_init(void) {
    gpio_init(PIN_POE_ACTIVE);   // input; 10 k pull-up on the board
    adc_init();
    adc_gpio_init(PIN_CC1_SENSE);
    adc_gpio_init(PIN_CC2_SENSE);
}

static uint32_t millivolts(uint channel) {
    adc_select_input(channel);
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += adc_read();
    return sum * 3300u / (16u * 4095u);
}

bool supply_is_poe(void) { return gpio_get(PIN_POE_ACTIVE); }

enum usb_offer supply_usb_offer(void) {
    return usb_offer_from_cc(millivolts(ADC_CC1), millivolts(ADC_CC2));
}
