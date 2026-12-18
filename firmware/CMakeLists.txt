# Iridian Node firmware (Raspberry Pi Pico SDK 2.x, C). Two programs: bringup
# (board tests) and iridian_node (the product).
cmake_minimum_required(VERSION 3.13)

# The board definition for the Iridian Node lives in boards/.
set(PICO_BOARD iridian_node CACHE STRING "Board")
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)

include(pico_sdk_import.cmake)

project(iridian_node_firmware C CXX ASM)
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
    hardware_watchdog
)

# Console on the USB-C port (USB serial). No UART: every pin is in use.
pico_enable_stdio_usb(bringup 1)
pico_enable_stdio_uart(bringup 0)

# Produces bringup.uf2 for drag-and-drop in USB boot mode.
pico_add_extra_outputs(bringup)

# --- The product firmware ---
add_subdirectory(core)

add_executable(iridian_node
    app/main.c
    app/dmx_hw.c
    app/net.c
    app/net_hw.c
    app/oled.c
    app/supply.c
    app/usb.c
)
pico_generate_pio_header(iridian_node ${CMAKE_CURRENT_LIST_DIR}/app/dmx_out.pio)
pico_generate_pio_header(iridian_node ${CMAKE_CURRENT_LIST_DIR}/app/dmx_in.pio)
target_include_directories(iridian_node PRIVATE app src)   # lwipopts.h, tusb_config.h, pins.h
target_compile_options(iridian_node PRIVATE -Wall -Wextra)
target_link_libraries(iridian_node
    iridian_core
    pico_stdlib
    pico_bootrom
    pico_lwip
    pico_lwip_arch
    pico_multicore
    pico_rand
    pico_unique_id
    tinyusb_device   # with our own descriptors, in app/usb.c
    hardware_adc
    hardware_dma
    hardware_watchdog
    hardware_i2c
    hardware_pio
    hardware_spi
)
pico_enable_stdio_usb(iridian_node 1)
# A terminal that stops reading must not hold up the rest for long (default 0.5 s).
target_compile_definitions(iridian_node PRIVATE PICO_STDIO_USB_STDOUT_TIMEOUT_US=10000)
pico_enable_stdio_uart(iridian_node 0)
pico_add_extra_outputs(iridian_node)
