# Iridian Node bring-up firmware (Raspberry Pi Pico SDK 2.x, C).
cmake_minimum_required(VERSION 3.13)

# The board definition for the Iridian Node lives in boards/.
set(PICO_BOARD iridian_node CACHE STRING "Board")
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)

include(pico_sdk_import.cmake)

project(iridian_node_bringup C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(bringup
    src/main.c
    src/board.c
    src/dmx.c
    src/eth.c
    src/i2c_bus.c
    src/power.c
)
pico_generate_pio_header(bringup ${CMAKE_CURRENT_LIST_DIR}/src/dmx_tx.pio)

target_compile_options(bringup PRIVATE -Wall -Wextra)
target_link_libraries(bringup
    pico_stdlib
    pico_bootrom
    hardware_adc
    hardware_i2c
    hardware_pio
    hardware_spi
)

# Console on the USB-C port (USB serial). No UART: every pin is in use.
pico_enable_stdio_usb(bringup 1)
pico_enable_stdio_uart(bringup 0)

# Produces bringup.uf2 for drag-and-drop in USB boot mode.
pico_add_extra_outputs(bringup)
