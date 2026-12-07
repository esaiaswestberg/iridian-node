// I2C bus: scan, MAC address from the 24AA02E48, and a display test.
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "bringup.h"

#define ADDR_OLED   0x3C
#define ADDR_EEPROM 0x50
#define TIMEOUT_US  20000

void i2c_bus_init(void) {
    i2c_init(i2c0, 100 * 1000);
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);   // 4.7 k pull-ups on the board
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
}

void i2c_scan(void) {
    int found = 0;
    for (uint8_t a = 0x08; a < 0x78; a++) {
        uint8_t b;
        if (i2c_read_timeout_us(i2c0, a, &b, 1, false, TIMEOUT_US) >= 0) {
            printf("  0x%02X%s\n", a, a == ADDR_OLED ? "  OLED" :
                   (a >= 0x50 && a <= 0x57) ? "  MAC EEPROM" : "");
            found++;
        }
    }
    printf("%d address(es) answered. The EEPROM answers on all of 0x50-0x57.\n", found);
}

// The 24AA02E48 holds a factory-programmed EUI-48 at 0xFA-0xFF.
void i2c_read_mac(void) {
    uint8_t reg = 0xFA, mac[6];
    if (i2c_write_timeout_us(i2c0, ADDR_EEPROM, &reg, 1, true, TIMEOUT_US) < 0 ||
        i2c_read_timeout_us(i2c0, ADDR_EEPROM, mac, 6, false, TIMEOUT_US) < 0) {
        printf("MAC EEPROM did not answer\n");
        return;
    }
    printf("MAC address %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

// SSD1306: charge pump on, display on, then "all pixels on" (or back to off).
void oled_all_on(bool on) {
    const uint8_t on_cmds[]  = { 0x00, 0xAE, 0x8D, 0x14, 0xAF, 0xA5 };
    const uint8_t off_cmds[] = { 0x00, 0xA4, 0xAE };
    const uint8_t *cmds = on ? on_cmds : off_cmds;
    size_t n = on ? sizeof on_cmds : sizeof off_cmds;
    if (i2c_write_timeout_us(i2c0, ADDR_OLED, cmds, n, false, TIMEOUT_US) < 0)
        printf("No display at 0x3C\n");
    else
        printf("Display: %s\n", on ? "every pixel should be lit" : "off");
}
