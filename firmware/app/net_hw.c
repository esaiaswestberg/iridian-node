#include "net_hw.h"

#include <string.h>

#include "hardware/i2c.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"

#include "pins.h"

// The W5500 is rated for 33 MHz. The next step up from here is 37.5 MHz.
#define SPI_HZ 25000000

#define EEPROM_ADDR 0x50
#define EEPROM_MAC  0xFA
#define I2C_TIMEOUT_US 20000

static void begin(uint16_t addr, uint8_t control) {
    uint8_t head[3] = {(uint8_t)(addr >> 8), (uint8_t)addr, control};
    gpio_put(PIN_ETH_CS, 0);
    spi_write_blocking(spi0, head, sizeof head);
}

static void bus_read(uint16_t addr, uint8_t control, uint8_t *buf, size_t len) {
    begin(addr, control);
    spi_read_blocking(spi0, 0, buf, len);
    gpio_put(PIN_ETH_CS, 1);
}

static void bus_write(uint16_t addr, uint8_t control, const uint8_t *buf, size_t len) {
    begin(addr, control);
    spi_write_blocking(spi0, buf, len);
    gpio_put(PIN_ETH_CS, 1);
}

static void reset(bool held) { gpio_put(PIN_ETH_RST, !held); }

const struct net_hw net_hw = {.bus = {bus_read, bus_write}, .reset = reset};

void net_hw_init(void) {
    gpio_init(PIN_ETH_RST);
    gpio_put(PIN_ETH_RST, 0);
    gpio_set_dir(PIN_ETH_RST, GPIO_OUT);
    gpio_init(PIN_ETH_CS);
    gpio_put(PIN_ETH_CS, 1);
    gpio_set_dir(PIN_ETH_CS, GPIO_OUT);

    spi_init(spi0, SPI_HZ);
    gpio_set_function(PIN_ETH_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ETH_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ETH_MOSI, GPIO_FUNC_SPI);

    i2c_init(i2c0, 100 * 1000);
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);   // 4.7 k pull-ups on the board
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
}

void net_hw_mac(uint8_t mac[6]) {
    uint8_t reg = EEPROM_MAC;
    if (i2c_write_timeout_us(i2c0, EEPROM_ADDR, &reg, 1, true, I2C_TIMEOUT_US) == 1 &&
        i2c_read_timeout_us(i2c0, EEPROM_ADDR, mac, 6, false, I2C_TIMEOUT_US) == 6 &&
        !(mac[0] & 1))   // a multicast address: not a real reading
        return;
    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    mac[0] = 0x02;       // "made up locally"
    memcpy(mac + 1, id.id + sizeof id.id - 5, 5);
}
