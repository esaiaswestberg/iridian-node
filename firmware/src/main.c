// Iridian Node bring-up firmware.
//
// A console on the USB-C port (USB serial) with one command per piece of
// hardware, for testing the first boards. See firmware/README.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/watchdog.h"
#include "hardware/structs/powman.h"
#include "tusb.h"
#include "bringup.h"

// The watchdog restarts the board if the program stops for this long. The
// longest command (eth: 3 s wait for a link) must fit with room to spare. A
// restart puts every pin back to its reset state, so the pull-downs on the
// board switch all ports off.
#define WATCHDOG_MS 8000
static bool watchdog_restart;
static uint32_t usb_reconnects;   // times the board re-joined the USB bus by itself   // this start was caused by the watchdog

static void help(void) {
    puts("Commands:\n"
         "  status            power source, USB current offer, mode switch, ports\n"
         "  port N on|off     switch a port's supply (N = 1-5)\n"
         "  led N on|off      port status LED\n"
         "  leds              light each LED in turn\n"
         "  dmx N [level]     send 2 s of DMX on port N, all channels at level (0-255, default 128)\n"
         "  rx N              watch port N's receive pin for 1 s\n"
         "  eth               W5500: reset, version register, link\n"
         "  i2c               scan the I2C bus\n"
         "  mac               read the MAC address from the EEPROM\n"
         "  oled on|off       light every pixel of the display / turn it off\n"
         "  boot              restart in USB boot mode (to load new firmware)\n"
         "  hold P 0|1        drive port P's line steadily low or high for 20 s\n"
         "  hang              stop the program on purpose, to test the watchdog\n"
         "  help");
}

// Reads a port number argument (1-5); returns 0-4, or -1 with a message.
static int arg_port(const char *s) {
    int n = s ? atoi(s) : 0;
    if (n < 1 || n > NUM_PORTS) { puts("Port number must be 1-5"); return -1; }
    return n - 1;
}

static int arg_onoff(const char *s) {
    if (s && !strcmp(s, "on")) return 1;
    if (s && !strcmp(s, "off")) return 0;
    puts("Say on or off");
    return -1;
}

static void run(char *line) {
    char *cmd = strtok(line, " \t");
    char *a1 = strtok(NULL, " \t");
    char *a2 = strtok(NULL, " \t");
    if (!cmd) return;

    if (!strcmp(cmd, "help")) {
        help();
    } else if (!strcmp(cmd, "status")) {
        power_report();
        printf("Mode switch %s\n", mode_is_ethernet() ? "Ethernet" : "USB");
        printf("USB reconnects %lu\n", (unsigned long)usb_reconnects);
        printf("Running for %lu s\n", (unsigned long)(to_ms_since_boot(get_absolute_time()) / 1000));
        uint32_t why = powman_hw->chip_reset;
        printf("Reset cause %s%s%s%s(%08lx)\n",
               why & POWMAN_CHIP_RESET_HAD_POR_BITS ? "power-on " : "",
               why & POWMAN_CHIP_RESET_HAD_BOR_BITS ? "supply-dip " : "",
               why & POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS ? "reset-button " : "",
               why & POWMAN_CHIP_RESET_HAD_GLITCH_DETECT_BITS ? "glitch " : "",
               (unsigned long)why);
        printf("Last start  %s\n", watchdog_restart ? "by the watchdog (the program had stopped)"
                                                    : "normal");
    } else if (!strcmp(cmd, "port")) {
        int p = arg_port(a1), on = p < 0 ? -1 : arg_onoff(a2);
        if (on < 0) return;
        port_power(p, on);
        printf("Port %d %s\n", p + 1, on ? "on" : "off");
    } else if (!strcmp(cmd, "led")) {
        int p = arg_port(a1), on = p < 0 ? -1 : arg_onoff(a2);
        if (on < 0) return;
        led_set(p, on);
    } else if (!strcmp(cmd, "leds")) {
        for (int p = 0; p < NUM_PORTS; p++) {
            led_set(p, true);
            sleep_ms(400);
            led_set(p, false);
        }
    } else if (!strcmp(cmd, "dmx")) {
        int p = arg_port(a1);
        if (p < 0) return;
        int level = a2 ? atoi(a2) : 128;
        if (level < 0 || level > 255) { puts("Level must be 0-255"); return; }
        led_set(p, true);
        dmx_send_frames(p, (uint8_t)level, 88);   // about 2 s at 44 frames/s
        led_set(p, false);
    } else if (!strcmp(cmd, "rx")) {
        int p = arg_port(a1);
        if (p >= 0) dmx_listen(p, 1000);
    } else if (!strcmp(cmd, "hold")) {
        int p = arg_port(a1);
        if (p < 0) return;
        if (!a2 || (strcmp(a2, "0") && strcmp(a2, "1"))) { puts("Use: hold P 0|1"); return; }
        led_set(p, true);
        dmx_hold(p, a2[0] == '1', 20000);
        led_set(p, false);
    } else if (!strcmp(cmd, "eth")) {
        eth_test();
    } else if (!strcmp(cmd, "i2c")) {
        i2c_scan();
    } else if (!strcmp(cmd, "mac")) {
        i2c_read_mac();
    } else if (!strcmp(cmd, "oled")) {
        int on = arg_onoff(a1);
        if (on >= 0) oled_all_on(on);
    } else if (!strcmp(cmd, "boot")) {
        puts("Restarting in USB boot mode");
        sleep_ms(100);
        for (int p = 0; p < NUM_PORTS; p++) port_power(p, false);
        reset_usb_boot(0, 0);
    } else if (!strcmp(cmd, "hang")) {
        printf("Stopping. The watchdog should restart the board within %d s.\n", WATCHDOG_MS / 1000);
        for (;;) tight_loop_contents();
    } else {
        printf("Unknown command '%s'. Type help.\n", cmd);
    }
}

// The computer's USB port can stop talking to the board without telling it:
// plugging a DMX cable into an XLR was seen to do this (an electrical
// disturbance; the computer's port goes quiet and the board sees a suspended
// bus that never resumes). If the bus stays suspended, drop off the bus and
// come back once, which makes the computer set the board up again. Only once
// per suspend, so a sleeping computer is not disturbed again and again.
#define USB_SUSPEND_RECONNECT_MS 1500

// Call often.
static void usb_recover_task(void) {
    static uint32_t since;
    static bool was_suspended, tried;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    bool suspended = tud_suspended();
    if (!suspended) { was_suspended = tried = false; return; }
    if (!was_suspended) { was_suspended = true; since = now; }
    if (tried || now - since < USB_SUSPEND_RECONNECT_MS) return;
    tried = true;
    usb_reconnects++;
    tud_disconnect();
    for (int i = 0; i < 5; i++) { sleep_ms(100); watchdog_update(); }
    tud_connect();
}

int main(void) {
    // Safe states first: ports off, drivers disabled, LEDs off.
    power_init();
    dmx_init();
    board_init();
    i2c_bus_init();
    stdio_init_all();
    watchdog_restart = watchdog_enable_caused_reboot();
    watchdog_enable(WATCHDOG_MS, true);

    char line[64];
    size_t len = 0;
    bool greeted = false;

    for (;;) {
        watchdog_update();
        usb_recover_task();
        if (stdio_usb_connected() && !greeted) {
            puts("\nIridian Node v0.2 bring-up. Type help.");

            if (watchdog_restart) puts("Note: the watchdog restarted the board (the program had stopped).");
            printf("> ");
            greeted = true;
        } else if (!stdio_usb_connected()) {
            greeted = false;
        }

        int c = getchar_timeout_us(10000);
        if (c == PICO_ERROR_TIMEOUT) continue;
        if (c == '\r' || c == '\n') {
            putchar('\n');
            line[len] = 0;
            run(line);
            len = 0;
            printf("> ");
        } else if ((c == 8 || c == 127) && len > 0) {
            len--;
            printf("\b \b");
        } else if (c >= 32 && c < 127 && len < sizeof line - 1) {
            line[len++] = (char)c;
            putchar(c);
        }
    }
}
