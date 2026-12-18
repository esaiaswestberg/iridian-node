// DMX512 output test and a simple line-activity check on the receive pin.
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/watchdog.h"
#include "bringup.h"
#include "dmx_tx.pio.h"

#define DMX_BAUD        250000
#define DMX_BREAK_US    176     // minimum 92 us
#define DMX_MAB_US      16      // minimum 12 us
#define DMX_SLOTS       512

static PIO pio = pio0;
static uint sm;
static uint offset;

void dmx_init(void) {
    offset = pio_add_program(pio, &dmx_tx_program);
    sm = pio_claim_unused_sm(pio, true);
    for (int p = 0; p < NUM_PORTS; p++) {
        gpio_init(PIN_DMX_DIR(p));
        gpio_put(PIN_DMX_DIR(p), 0);          // receive
        gpio_set_dir(PIN_DMX_DIR(p), GPIO_OUT);
        gpio_init(PIN_DMX_RX(p));
        gpio_set_dir(PIN_DMX_RX(p), GPIO_IN);
        dmx_port_idle(p, false);
    }
}

// Idle state of a port's TX and DIR pins.
// Powered: TX driven high (line idle), DIR low (receiving).
// Unpowered: TX floating and DIR low, so nothing feeds the ADM2587E.
void dmx_port_idle(int port, bool powered) {
    uint tx = PIN_DMX_TX(port);
    gpio_put(PIN_DMX_DIR(port), 0);
    gpio_init(tx);
    gpio_disable_pulls(tx);
    if (powered) {
        gpio_put(tx, 1);
        gpio_set_dir(tx, GPIO_OUT);
    } else {
        gpio_set_dir(tx, GPIO_IN);
    }
}

static void sm_start(uint tx) {
    pio_sm_set_enabled(pio, sm, false);
    pio_sm_config c = dmx_tx_program_get_default_config(offset);
    sm_config_set_out_shift(&c, true, false, 32);     // LSB first, no autopull
    sm_config_set_out_pins(&c, tx, 1);
    sm_config_set_sideset_pins(&c, tx);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (8.0f * DMX_BAUD));
    pio_sm_set_pins_with_mask(pio, sm, 1u << tx, 1u << tx);
    pio_sm_set_consecutive_pindirs(pio, sm, tx, 1, true);
    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);
}

static void wait_sent(void) {
    while (!pio_sm_is_tx_fifo_empty(pio, sm)) tight_loop_contents();
    busy_wait_us(100);            // the last slot (44 us) leaves the shifter
}

// Sends `frames` DMX frames with every channel at `level`.
void dmx_send_frames(int port, uint8_t level, int frames) {
    uint tx = PIN_DMX_TX(port);
    if (!port_is_on(port)) {
        printf("Port %d is off. Turn it on first: port %d on\n", port + 1, port + 1);
        return;
    }
    gpio_put(PIN_DMX_DIR(port), 1);           // drive the line
    sleep_ms(1);
    sm_start(tx);

    absolute_time_t t0 = get_absolute_time();
    for (int f = 0; f < frames; f++) {
        // Break and mark-after-break, driven directly.
        gpio_put(tx, 0);
        gpio_set_function(tx, GPIO_FUNC_SIO);
        busy_wait_us(DMX_BREAK_US);
        gpio_put(tx, 1);
        busy_wait_us(DMX_MAB_US);
        gpio_set_function(tx, GPIO_FUNC_PIO0);

        pio_sm_put_blocking(pio, sm, 0);      // start code
        for (int i = 0; i < DMX_SLOTS; i++) pio_sm_put_blocking(pio, sm, level);
        wait_sent();
    }
    int64_t us = absolute_time_diff_us(t0, get_absolute_time());

    pio_sm_set_enabled(pio, sm, false);
    dmx_port_idle(port, true);                // back to receive
    printf("Port %d: sent %d frames, all channels at %d, %.1f frames/s\n",
           port + 1, frames, level, frames * 1e6 / (double)us);
}

// Watches the receive pin: reports its idle level and counts edges.
// With nothing connected the line bias should hold it high with no edges.
void dmx_listen(int port, int ms) {
    uint rx = PIN_DMX_RX(port);
    if (!port_is_on(port)) {
        printf("Port %d is off. Turn it on first: port %d on\n", port + 1, port + 1);
        return;
    }
    gpio_put(PIN_DMX_DIR(port), 0);
    bool last = gpio_get(rx);
    bool first = last;
    uint32_t edges = 0, samples = 0, high = 0;
    absolute_time_t end = make_timeout_time_ms(ms);
    while (!time_reached(end)) {
        bool now = gpio_get(rx);
        if (now != last) { edges++; last = now; }
        samples++;
        high += now;
    }
    printf("Port %d RX: level %d at start, %lu edges in %d ms, high %.1f %% of the time%s\n",
           port + 1, first, (unsigned long)edges, ms, 100.0 * high / samples,
           edges ? " (data on the line)" : " (line idle)");
}

// Drives the line to one steady level, to measure the driver with a multimeter:
// high = idle (mark), XLR pin 3 above pin 2; low = break (space), pin 3 below pin 2.
void dmx_hold(int port, bool high, int ms) {
    uint tx = PIN_DMX_TX(port);
    if (!port_is_on(port)) {
        printf("Port %d is off. Turn it on first: port %d on\n", port + 1, port + 1);
        return;
    }
    gpio_put(tx, high);
    gpio_put(PIN_DMX_DIR(port), 1);           // drive the line
    printf("Port %d: driving the line %s for %d s\n", port + 1, high ? "high" : "low", ms / 1000);
    for (int t = 0; t < ms; t += 100) {
        sleep_ms(100);
        watchdog_update();
    }
    dmx_port_idle(port, true);                // back to receive
    printf("Port %d: released\n", port + 1);
}
