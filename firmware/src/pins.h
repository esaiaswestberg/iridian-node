// Iridian Node v0.2 pin map (RP2350B). Must match main.ato.
#ifndef PINS_H
#define PINS_H

#define NUM_PORTS 5

// DMX ports 1-5: TX, DIR, RX on three consecutive pins per port.
#define PIN_DMX_TX(p)  (0 + 3 * (p))   // to ADM2587E TxD
#define PIN_DMX_DIR(p) (1 + 3 * (p))   // DE and /RE tied: high = drive the line
#define PIN_DMX_RX(p)  (2 + 3 * (p))   // from ADM2587E RxD (10 k pull-up)

// W5500 on SPI0
#define PIN_ETH_MISO 16
#define PIN_ETH_CS   17   // 10 k pull-up on the board
#define PIN_ETH_SCK  18
#define PIN_ETH_MOSI 19
#define PIN_ETH_INT  20
#define PIN_ETH_RST  21   // 4.7 k pull-down on the board: held in reset

// I2C0: OLED (0x3C) and MAC EEPROM (answers on 0x50-0x57)
#define PIN_I2C_SDA 24
#define PIN_I2C_SCL 25

// Port status LEDs 1-5, active high
#define PIN_LED(p) (26 + (p))

// Mode switch: low = USB, high = Ethernet
#define PIN_MODE 31

// High = the power mux has selected PoE
#define PIN_POE_ACTIVE 32

// Port power switches 1-5 (TPS22919): high = on, 1 k pull-down on the board
#define PIN_DMX_EN(p) (33 + (p))

// Analog inputs (on the RP2350B, ADC channel n is GPIO40 + n)
#define PIN_CC1_SENSE  40   // ADC0, USB-C CC1 through 10 k
#define PIN_CC2_SENSE  41   // ADC1, USB-C CC2 through 10 k
#define PIN_VBUS_SENSE 42   // ADC2, VBUS / 2
#define ADC_CC1  0
#define ADC_CC2  1
#define ADC_VBUS 2

#endif
