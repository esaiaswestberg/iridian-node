// Pins that are plain inputs and outputs: LEDs and the mode switch.
#include "pico/stdlib.h"
#include "bringup.h"

// Guards against building for the 30-pin RP2350A by mistake: this board
// uses GPIO32-42, which only the RP2350B has.
_Static_assert(NUM_BANK0_GPIOS == 48, "Build with PICO_BOARD=iridian_node (RP2350B)");

void board_init(void) {
    for (int p = 0; p < NUM_PORTS; p++) {
        gpio_init(PIN_LED(p));
        gpio_put(PIN_LED(p), 0);
        gpio_set_dir(PIN_LED(p), GPIO_OUT);
    }
    gpio_init(PIN_MODE);          // 10 k pull-up on the board
    gpio_set_dir(PIN_MODE, GPIO_IN);
}

void led_set(int port, bool on) { gpio_put(PIN_LED(port), on); }

bool mode_is_ethernet(void) { return gpio_get(PIN_MODE); }
