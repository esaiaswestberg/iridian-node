// Board definition for the Iridian Node v0.2 (RP2350B, 16 MB W25Q128JV flash,
// 12 MHz crystal). Pin functions are in src/pins.h.

pico_board_cmake_set(PICO_PLATFORM, rp2350)

#ifndef _BOARDS_IRIDIAN_NODE_H
#define _BOARDS_IRIDIAN_NODE_H

// For board detection
#define IRIDIAN_NODE

// The RP2350B (QFN-80) has 48 GPIOs; ADC inputs are GPIO40-47.
#define PICO_RP2350A 0

// --- FLASH ---
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1

#ifndef PICO_FLASH_SPI_CLKDIV
#define PICO_FLASH_SPI_CLKDIV 2
#endif

pico_board_cmake_set_default(PICO_FLASH_SIZE_BYTES, (16 * 1024 * 1024))
#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (16 * 1024 * 1024)
#endif

pico_board_cmake_set_default(PICO_RP2350_A2_SUPPORTED, 1)
#ifndef PICO_RP2350_A2_SUPPORTED
#define PICO_RP2350_A2_SUPPORTED 1
#endif

// No UART console and no on-board "default" LED: every pin has a job.

#endif
