// DMX hardware: per port a PIO state machine, a DMA channel, the transceiver's
// direction pin and the port's power switch.
#include "dmx_hw.h"

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/critical_section.h"
#include "pico/stdlib.h"

#include "dmx_in.pio.h"
#include "dmx_out.pio.h"
#include "pins.h"

_Static_assert(NUM_PORTS == DMX_NUM_PORTS, "pins.h and dmx.h disagree");
_Static_assert(NUM_BANK0_GPIOS == 48, "Build with PICO_BOARD=iridian_node (RP2350B)");

#define PIO_HZ 2000000

static struct {
    PIO pio;
    uint sm;
    uint offset;
    uint dma;
} hw[NUM_PORTS];

static critical_section_t cs;

// One receiver for RDM answers, pointed at whichever port is listening. Only
// one port listens at a time.
#define RX_PIO pio2
#define RX_SM  0
static uint rx_offset;
static int rx_port = -1;

// TX floating and DIR low, so nothing feeds an unpowered ADM2587E. The input
// is off too, so a floating pin cannot leak (RP2350 erratum E9).
static void release(int port) {
    uint tx = PIN_DMX_TX(port);
    gpio_put(PIN_DMX_DIR(port), 0);
    gpio_set_function(tx, GPIO_FUNC_NULL);
    gpio_disable_pulls(tx);
    gpio_set_input_enabled(tx, false);
}

// Abandons any packet. The state machine ends up stopped, with an empty FIFO.
static void stop(int port) {
    pio_sm_set_enabled(hw[port].pio, hw[port].sm, false);
    dma_channel_abort(hw[port].dma);
    pio_sm_clear_fifos(hw[port].pio, hw[port].sm);
}

// State machine waiting for a packet, TX at its idle level.
static void ready(int port) {
    PIO pio = hw[port].pio;
    uint sm = hw[port].sm, tx = PIN_DMX_TX(port);

    pio_sm_config c = dmx_out_program_get_default_config(hw[port].offset);
    sm_config_set_out_pins(&c, tx, 1);
    sm_config_set_set_pins(&c, tx, 1);
    sm_config_set_out_shift(&c, true, false, 32);   // LSB first, no autopull
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / PIO_HZ);
    pio_sm_init(pio, sm, hw[port].offset, &c);

    pio_sm_set_pins_with_mask(pio, sm, 1u << tx, 1u << tx);
    pio_sm_set_consecutive_pindirs(pio, sm, tx, 1, true);
    pio_gpio_init(pio, tx);
    pio_sm_set_enabled(pio, sm, true);
}

static void hw_power(int port, bool on) { gpio_put(PIN_DMX_EN(port), on); }

static void hw_line(int port, enum dmx_line state) {
    if (state == DMX_LINE_DRIVEN) {
        gpio_put(PIN_DMX_DIR(port), 1);
        return;
    }
    gpio_put(PIN_DMX_DIR(port), 0);
    stop(port);
    if (state == DMX_LINE_IDLE) ready(port);
    else release(port);
}

static void hw_start(int port, const uint8_t *frame, size_t len) {
    PIO pio = hw[port].pio;
    uint sm = hw[port].sm;
    pio_interrupt_clear(pio, sm);
    pio_sm_put(pio, sm, len - 1);
    dma_channel_transfer_from_buffer_now(hw[port].dma, frame, len);
}

// The state machine raises its flag when the last slot is out.
static bool hw_busy(int port) { return !pio_interrupt_get(hw[port].pio, hw[port].sm); }

static void hw_rx_end(int port) {
    if (rx_port != port) return;
    pio_sm_set_enabled(RX_PIO, RX_SM, false);
    gpio_set_input_enabled(PIN_DMX_RX(port), false);
    rx_port = -1;
}

static void hw_rx_begin(int port) {
    if (rx_port >= 0) hw_rx_end(rx_port);
    uint rx = PIN_DMX_RX(port);
    gpio_set_function(rx, GPIO_FUNC_NULL);   // read only; the board pulls it up
    gpio_disable_pulls(rx);
    gpio_set_input_enabled(rx, true);

    pio_sm_config c = dmx_in_program_get_default_config(rx_offset);
    sm_config_set_in_pins(&c, rx);
    sm_config_set_jmp_pin(&c, rx);
    sm_config_set_in_shift(&c, true, false, 32);   // LSB first, no autopush
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / PIO_HZ);
    pio_sm_init(RX_PIO, RX_SM, rx_offset, &c);
    pio_sm_clear_fifos(RX_PIO, RX_SM);
    pio_interrupt_clear(RX_PIO, RX_SM);
    pio_sm_set_enabled(RX_PIO, RX_SM, true);
    rx_port = port;
}

static size_t hw_rx_read(int port, uint8_t *buf, size_t size, bool *bad) {
    if (rx_port != port) return 0;
    size_t n = 0;
    while (n < size && !pio_sm_is_rx_fifo_empty(RX_PIO, RX_SM))
        buf[n++] = (uint8_t)(pio_sm_get(RX_PIO, RX_SM) >> 24);
    if (pio_interrupt_get(RX_PIO, RX_SM)) {
        pio_interrupt_clear(RX_PIO, RX_SM);
        *bad = true;
    }
    return n;
}

static void hw_lock(void) { critical_section_enter_blocking(&cs); }
static void hw_unlock(void) { critical_section_exit(&cs); }

const struct dmx_hw dmx_hw = {
    .power = hw_power,
    .line = hw_line,
    .start = hw_start,
    .busy = hw_busy,
    .rx_begin = hw_rx_begin,
    .rx_read = hw_rx_read,
    .rx_end = hw_rx_end,
    .lock = hw_lock,
    .unlock = hw_unlock,
};

void dmx_hw_init(void) {
    critical_section_init(&cs);

    // Four state machines per PIO block: ports 1-4 on pio0, port 5 on pio1.
    uint offset[2] = {pio_add_program(pio0, &dmx_out_program),
                      pio_add_program(pio1, &dmx_out_program)};

    rx_offset = pio_add_program(RX_PIO, &dmx_in_program);
    pio_sm_claim(RX_PIO, RX_SM);

    for (int p = 0; p < NUM_PORTS; p++) {
        gpio_set_input_enabled(PIN_DMX_RX(p), false);
        gpio_init(PIN_DMX_EN(p));
        gpio_put(PIN_DMX_EN(p), 0);
        gpio_set_dir(PIN_DMX_EN(p), GPIO_OUT);
        gpio_init(PIN_DMX_DIR(p));
        gpio_put(PIN_DMX_DIR(p), 0);
        gpio_set_dir(PIN_DMX_DIR(p), GPIO_OUT);
        release(p);

        hw[p].pio = p < 4 ? pio0 : pio1;
        hw[p].offset = offset[p / 4];
        hw[p].sm = (uint)p % 4;
        pio_sm_claim(hw[p].pio, hw[p].sm);

        hw[p].dma = (uint)dma_claim_unused_channel(true);
        dma_channel_config c = dma_channel_get_default_config(hw[p].dma);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
        channel_config_set_read_increment(&c, true);
        channel_config_set_write_increment(&c, false);
        channel_config_set_dreq(&c, pio_get_dreq(hw[p].pio, hw[p].sm, true));
        dma_channel_configure(hw[p].dma, &c, &hw[p].pio->txf[hw[p].sm], NULL, 0, false);
    }
}
