// Iridian Node firmware.
//
// Core 1 sends DMX and nothing else. Core 0 does the rest. For now that is
// deciding how many ports the power source can feed, and a console on the
// USB-C port for setting levels by hand. The console is a stand-in until the
// USB and Ethernet links are written.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/bootrom.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "dmx_hw.h"
#include "pins.h"
#include "supply.h"

static struct dmx_output ports[NUM_PORTS];
static struct power_budget budget;
static uint8_t levels[NUM_PORTS][DMX_SLOTS];   // as set on the console

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void core1_main(void) {
    for (;;)
        for (int p = 0; p < NUM_PORTS; p++) dmx_output_poll(&ports[p], time_us_64());
}

// The first ports get the power, up to as many as the source can feed.
static void power_task(void) {
    int n = power_budget_update(&budget, supply_is_poe(), supply_usb_offer(),
                                gpio_get(PIN_MODE), now_ms());
    for (int p = 0; p < NUM_PORTS; p++) dmx_output_enable(&ports[p], p < n);
}

static void help(void) {
    puts("Commands (P = port 1-5 or all, C = channel 1-512, L = level 0-255):\n"
         "  status            power and ports\n"
         "  set P C L         one channel\n"
         "  fill P L          every channel\n"
         "  loss P hold|fade|stop   what to do when levels stop coming\n"
         "  end P             act as if the source had stopped\n"
         "  boot              restart in USB boot mode (to load new firmware)");
}

static void status(void) {
    static const char *const offer[] = {"default (0.5 A)", "1.5 A", "3 A"};
    static const char *const signal[] = {"no data yet", "live", "lost: holding",
                                         "lost: fading", "lost: blackout", "lost: stopped"};
    printf("Power from %s. USB offers %s. Ports allowed on: %d\n",
           supply_is_poe() ? "PoE" : "USB", offer[budget.offer], budget.ports);
    for (int p = 0; p < NUM_PORTS; p++) {
        struct dmx_output_status s = dmx_output_status(&ports[p]);
        printf("Port %d: %s, %s, %lu frames, %lu stuck\n", p + 1,
               !s.powered ? "off" : s.sending ? "sending" : "not sending",
               signal[s.signal], (unsigned long)s.frames, (unsigned long)s.stalls);
    }
}

// A number from lo to hi, or -1.
static int number(const char *s, int lo, int hi) {
    if (!s || !*s) return -1;
    char *end;
    long n = strtol(s, &end, 10);
    return *end || n < lo || n > hi ? -1 : (int)n;
}

static bool command(int p, const char *cmd, const char *a, const char *b) {
    if (!strcmp(cmd, "set") || !strcmp(cmd, "fill")) {
        if (*cmd == 's') {
            int channel = number(a, 1, DMX_SLOTS), level = number(b, 0, 255);
            if (channel < 0 || level < 0) return false;
            levels[p][channel - 1] = (uint8_t)level;
        } else {
            int level = number(a, 0, 255);
            if (level < 0) return false;
            memset(levels[p], level, DMX_SLOTS);
        }
        return dmx_output_write(&ports[p], DMX_START_CODE_NULL, levels[p], DMX_SLOTS, now_ms());
    }
    if (!strcmp(cmd, "loss") && a) {
        struct signal_loss_config c = SIGNAL_LOSS_CONFIG_DEFAULT;
        if (!strcmp(a, "hold")) c.mode = SIGNAL_LOSS_HOLD;
        else if (!strcmp(a, "fade")) c.mode = SIGNAL_LOSS_FADE;
        else if (!strcmp(a, "stop")) c.mode = SIGNAL_LOSS_STOP;
        else return false;
        dmx_output_set_config(&ports[p], c);
        return true;
    }
    if (!strcmp(cmd, "end")) {
        dmx_output_terminated(&ports[p]);
        return true;
    }
    return false;
}

static void run(char *line) {
    char *cmd = strtok(line, " "), *port = strtok(NULL, " ");
    char *a = strtok(NULL, " "), *b = strtok(NULL, " ");
    if (!cmd) return;
    if (!strcmp(cmd, "status")) { status(); return; }
    if (!strcmp(cmd, "boot")) {
        for (int p = 0; p < NUM_PORTS; p++) dmx_output_enable(&ports[p], false);
        sleep_ms(100);
        reset_usb_boot(0, 0);
    }
    bool all = port && !strcmp(port, "all");
    int one = number(port, 1, NUM_PORTS) - 1;
    bool ok = all || one >= 0;
    for (int p = 0; ok && p < NUM_PORTS; p++)
        if (all || p == one) ok = command(p, cmd, a, b);
    if (!ok) help();
}

static void console_task(void) {
    static char line[64];
    static size_t len;
    int c = getchar_timeout_us(0);
    if (c == '\r' || c == '\n') {
        putchar('\n');
        line[len] = 0;
        len = 0;
        run(line);
        printf("> ");
    } else if ((c == 8 || c == 127) && len > 0) {
        len--;
        printf("\b \b");
    } else if (c >= 32 && c < 127 && len < sizeof line - 1) {
        line[len++] = (char)c;
        putchar(c);
    }
}

int main(void) {
    dmx_hw_init();   // safe states first
    supply_init();
    gpio_init(PIN_MODE);   // input; 10 k pull-up on the board
    for (int p = 0; p < NUM_PORTS; p++)
        dmx_output_init(&ports[p], &dmx_hw, p, SIGNAL_LOSS_CONFIG_DEFAULT);
    power_budget_init(&budget, now_ms());
    multicore_launch_core1(core1_main);
    stdio_init_all();

    absolute_time_t next = get_absolute_time();
    for (;;) {
        console_task();
        if (time_reached(next)) {
            power_task();
            next = make_timeout_time_ms(10);
        }
    }
}
