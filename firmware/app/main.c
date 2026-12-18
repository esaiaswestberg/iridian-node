// Iridian Node firmware.
//
// Core 1 sends DMX and nothing else. Core 0 does the rest: Ethernet (Art-Net and
// sACN), the USB-C port (the link to our own software, and a console for
// testing), and deciding how many ports the power source can feed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/multicore.h"
#include "pico/rand.h"
#include "pico/stdlib.h"

#include "dmx_hw.h"
#include "net_hw.h"
#include "oled.h"
#include "pins.h"
#include "supply.h"
#include "usb.h"

static struct dmx_output ports[NUM_PORTS];
static struct power_budget budget;
static struct node node;
static struct usb_link usb_link;
static uint8_t levels[NUM_PORTS][DMX_SLOTS];   // as set on the console

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// The watchdog restarts the board if either core stops. Core 0 feeds it, but
// only while core 1 (DMX) is still counting. A restart puts every pin back to
// its reset state, so the pull-downs on the board switch all ports off; the
// firmware then starts again from the safe state.
#define WATCHDOG_MS 2000      // core 0 may be this late (a full console print is far shorter)
#define CORE1_STALL_MS 500    // core 1 may go this long without a round of its loop
static volatile uint32_t core1_rounds;
static bool watchdog_restart;   // this start was caused by the watchdog

static void core1_main(void) {
    for (;;) {
        for (int p = 0; p < NUM_PORTS; p++) dmx_output_poll(&ports[p], time_us_64());
        core1_rounds++;
    }
}

static void watchdog_task(void) {
    static uint32_t seen, at_ms;
    uint32_t rounds = core1_rounds;
    if (rounds != seen) {
        seen = rounds;
        at_ms = now_ms();
    }
    if (now_ms() - at_ms < CORE1_STALL_MS) watchdog_update();
}

// The mode switch: low = USB, high = Ethernet. A change must last, since switch
// contacts bounce.
static bool ethernet_mode(void) {
    static bool mode, seen;
    static uint32_t since;
    if (gpio_get(PIN_MODE) != seen) {
        seen = !seen;
        since = now_ms();
    }
    if (now_ms() - since >= 50) mode = seen;
    return mode;
}

static void node_levels(int p, const uint8_t *slots, size_t len, uint32_t at_ms) {
    dmx_output_write(&ports[p], DMX_START_CODE_NULL, slots, len, at_ms);
}

static void node_terminated(int p) { dmx_output_terminated(&ports[p]); }

static void node_set_port_loss(int p, struct signal_loss_config config) {
    dmx_output_set_config(&ports[p], config);
}

static const struct node_io node_io = {
    .send = net_send,
    .levels = node_levels,
    .terminated = node_terminated,
    .set_loss = node_set_port_loss,
    .universe = net_universe,
    .random = get_rand_32,
};

// The first ports get the power, up to as many as the source can feed.
static void power_task(void) {
    int n = power_budget_update(&budget, supply_is_poe(), supply_usb_offer(),
                                ethernet_mode(), now_ms());
    for (int p = 0; p < NUM_PORTS; p++) dmx_output_enable(&ports[p], p < n);
}

// The display: what it shows is worked out a few times a second.
static void screen_task(void) {
    static uint8_t picture[SCREEN_BYTES];
    static uint32_t drawn_ms;
    static bool drawn;
    if (!drawn || now_ms() - drawn_ms >= 250) {
        struct net_status e = net_status();
        struct screen_info info = {
            .ethernet_mode = ethernet_mode(),
            .poe = supply_is_poe(),
            .offer = budget.offer,
            .ports_allowed = budget.ports,
            .chip = e.chip, .link = e.link, .dhcp = e.dhcp,
        };
        memcpy(info.ip, e.ip, 4);
        for (int p = 0; p < NUM_PORTS; p++) {
            info.universe[p] = node.port[p].universe;
            info.port[p] = dmx_output_status(&ports[p]);
        }
        screen_render(&info, picture);
        drawn = true;
        drawn_ms = now_ms();
    }
    oled_task(picture, now_ms());
}

// Restarts in USB boot mode, with the ports off.
static void boot(void) {
    for (int p = 0; p < NUM_PORTS; p++) dmx_output_enable(&ports[p], false);
    sleep_ms(100);
    reset_usb_boot(0, 0);
}

static void link_status(struct usb_link_status *s) {
    s->ethernet_mode = ethernet_mode();
    s->poe = supply_is_poe();
    s->offer = budget.offer;
    s->ports_allowed = budget.ports;
    for (int p = 0; p < NUM_PORTS; p++) s->port[p] = dmx_output_status(&ports[p]);
}

static const struct usb_link_io link_io = {
    .send = usb_send,
    .status = link_status,
    .ethernet_mode = ethernet_mode,
    .boot = boot,
};

static void help(void) {
    puts("Commands (P = port 1-5 or all, C = channel 1-512, L = level 0-255):\n"
         "  status            power, network and ports\n"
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
    printf("Display: %s\n", oled_present() ? "connected" : "none found");
    if (watchdog_restart) puts("Last start: by the watchdog (the program had stopped)");
    if (usb_reconnects()) printf("USB bus re-joined %lu times\n", (unsigned long)usb_reconnects());
    struct net_status e = net_status();
    const uint8_t *m = node.mac;
    printf("Mode switch: %s. MAC address %02X:%02X:%02X:%02X:%02X:%02X\n",
           ethernet_mode() ? "Ethernet" : "USB", m[0], m[1], m[2], m[3], m[4], m[5]);
    if (ethernet_mode())
        printf("Ethernet chip %s, cable %s, address %d.%d.%d.%d (%s)\n"
               "Frames: %lu received, %lu for others, %lu sent, %lu errors\n",
               e.chip ? "OK" : "not answering", e.link ? "connected" : "not connected",
               e.ip[0], e.ip[1], e.ip[2], e.ip[3], e.dhcp ? "DHCP" : "fixed or none",
               (unsigned long)e.received, (unsigned long)e.skipped,
               (unsigned long)e.sent, (unsigned long)e.errors);
    for (int p = 0; p < NUM_PORTS; p++) {
        struct dmx_output_status s = dmx_output_status(&ports[p]);
        printf("Port %d: universe %u, %s, %s, %lu frames, %lu stuck\n", p + 1, node.port[p].universe,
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
        enum signal_loss_mode mode;
        if (!strcmp(a, "hold")) mode = SIGNAL_LOSS_HOLD;
        else if (!strcmp(a, "fade")) mode = SIGNAL_LOSS_FADE;
        else if (!strcmp(a, "stop")) mode = SIGNAL_LOSS_STOP;
        else return false;
        node_set_loss(&node, p, mode, SIGNAL_LOSS_DEFAULT_FADE_MS);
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
    if (!strcmp(cmd, "boot")) boot();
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
    net_hw_init();
    supply_init();
    gpio_init(PIN_MODE);   // input; 10 k pull-up on the board
    for (int p = 0; p < NUM_PORTS; p++)
        dmx_output_init(&ports[p], &dmx_hw, p, SIGNAL_LOSS_CONFIG_DEFAULT);
    uint8_t mac[6];
    net_hw_mac(mac);
    oled_init();
    node_init(&node, &node_io, mac);
    net_init(&net_hw, &node);
    power_budget_init(&budget, now_ms());
    multicore_launch_core1(core1_main);
    usb_link_init(&usb_link, &link_io, &node);
    usb_init(&usb_link);
    stdio_init_all();
    watchdog_restart = watchdog_enable_caused_reboot();
    watchdog_enable(WATCHDOG_MS, true);

    absolute_time_t next = get_absolute_time();
    for (;;) {
        watchdog_task();
        usb_poll(now_ms());
        console_task();
        net_poll(ethernet_mode(), now_ms());
        if (time_reached(next)) {
            screen_task();
            power_task();
            next = make_timeout_time_ms(10);
        }
    }
}
