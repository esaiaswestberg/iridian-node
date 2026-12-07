// W5500 check: reset, read the version register, report the link.
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "bringup.h"

#define W5500_VERSIONR 0x0039   // reads 0x04
#define W5500_PHYCFGR  0x002E   // bit 0 link, bit 1 speed, bit 2 duplex

static uint8_t w5500_read_common(uint16_t addr) {
    // Address, then control byte: common register block, read, variable length.
    uint8_t tx[4] = { addr >> 8, addr & 0xFF, 0x00, 0x00 };
    uint8_t rx[4];
    gpio_put(PIN_ETH_CS, 0);
    spi_write_read_blocking(spi0, tx, rx, 4);
    gpio_put(PIN_ETH_CS, 1);
    return rx[3];
}

void eth_test(void) {
    gpio_init(PIN_ETH_CS);
    gpio_put(PIN_ETH_CS, 1);
    gpio_set_dir(PIN_ETH_CS, GPIO_OUT);
    gpio_init(PIN_ETH_INT);
    gpio_set_dir(PIN_ETH_INT, GPIO_IN);
    gpio_pull_up(PIN_ETH_INT);

    spi_init(spi0, 1000 * 1000);
    gpio_set_function(PIN_ETH_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ETH_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ETH_MOSI, GPIO_FUNC_SPI);

    // Reset pulse, then release. The board's pull-down holds the chip in
    // reset until this point.
    gpio_init(PIN_ETH_RST);
    gpio_put(PIN_ETH_RST, 0);
    gpio_set_dir(PIN_ETH_RST, GPIO_OUT);
    sleep_ms(2);
    gpio_put(PIN_ETH_RST, 1);
    sleep_ms(200);                // internal PLL lock

    uint8_t ver = w5500_read_common(W5500_VERSIONR);
    printf("W5500 version register: 0x%02X %s\n", ver, ver == 0x04 ? "(OK)" : "(expected 0x04)");
    if (ver != 0x04) return;

    printf("Waiting up to 3 s for a link...\n");
    uint8_t phy = 0;
    for (int i = 0; i < 30; i++) {
        phy = w5500_read_common(W5500_PHYCFGR);
        if (phy & 1) break;
        sleep_ms(100);
    }
    if (phy & 1)
        printf("Link up: %s Mbit/s, %s duplex\n", (phy & 2) ? "100" : "10", (phy & 4) ? "full" : "half");
    else
        printf("No link (PHYCFGR 0x%02X). Is a cable connected?\n", phy);
}
