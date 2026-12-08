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

foreach(name dmx rdm rdm_discovery artnet sacn signal_loss dmx_output dmx_pio power_budget node)
    add_executable(test_${name} test_${name}.c)
    target_compile_options(test_${name} PRIVATE -Wall -Wextra)
    target_link_libraries(test_${name} iridian_core)
    target_compile_definitions(test_${name} PRIVATE
        FIRMWARE_DIR="${CMAKE_CURRENT_LIST_DIR}/..")
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()
