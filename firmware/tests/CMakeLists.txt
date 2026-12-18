# Tests of firmware/core, run on the computer with its own compiler. No board.
cmake_minimum_required(VERSION 3.13)
project(iridian_core_tests C)

# Stop on any read or write outside a buffer, and on undefined behaviour.
option(SANITIZE "Build with address and undefined-behaviour sanitizers" ON)
if(SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -g)
    add_link_options(-fsanitize=address,undefined)
endif()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../core core)
enable_testing()

foreach(name dmx rdm rdm_discovery artnet sacn signal_loss dmx_output dmx_pio power_budget node w5500 usb_link screen)
    add_executable(test_${name} test_${name}.c)
    target_compile_options(test_${name} PRIVATE -Wall -Wextra)
    target_link_libraries(test_${name} iridian_core)
    target_compile_definitions(test_${name} PRIVATE
        FIRMWARE_DIR="${CMAKE_CURRENT_LIST_DIR}/..")
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()

# The whole Ethernet path needs the lwIP library, which is part of the Pico SDK.
if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
set(LWIP_DIR ${PICO_SDK_PATH}/lib/lwip)
if(EXISTS ${LWIP_DIR}/src/Filelists.cmake)
    file(GLOB LWIP_SOURCES ${LWIP_DIR}/src/core/*.c ${LWIP_DIR}/src/core/ipv4/*.c)
    add_executable(test_net test_net.c ../app/net.c ${LWIP_SOURCES}
        ${LWIP_DIR}/src/netif/ethernet.c)
    target_include_directories(test_net PRIVATE ../app lwip_host)
    target_include_directories(test_net SYSTEM PRIVATE ${LWIP_DIR}/src/include)
    target_compile_definitions(test_net PRIVATE MEM_ALIGNMENT=8)
    set_source_files_properties(test_net.c ../app/net.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
    if(SANITIZE)
        # lwIP reads packet fields at odd addresses on purpose.
        target_compile_options(test_net PRIVATE -fno-sanitize=alignment)
    endif()
    target_link_libraries(test_net iridian_core)
    add_test(NAME net COMMAND test_net)
    set_tests_properties(net PROPERTIES TIMEOUT 60)
else()
    message(WARNING "Leaving out the network test: pass -DPICO_SDK_PATH=... to an SDK with lwIP")
endif()
