# Hardware-independent protocol core: plain C11, no Pico SDK.
# Used by firmware/tests on the host, and by the product firmware.
add_library(iridian_core STATIC
    ${CMAKE_CURRENT_LIST_DIR}/artnet.c
    ${CMAKE_CURRENT_LIST_DIR}/dmx.c
    ${CMAKE_CURRENT_LIST_DIR}/dmx_output.c
    ${CMAKE_CURRENT_LIST_DIR}/node.c
    ${CMAKE_CURRENT_LIST_DIR}/power_budget.c
    ${CMAKE_CURRENT_LIST_DIR}/rdm.c
    ${CMAKE_CURRENT_LIST_DIR}/rdm_discovery.c
    ${CMAKE_CURRENT_LIST_DIR}/sacn.c
    ${CMAKE_CURRENT_LIST_DIR}/screen.c
    ${CMAKE_CURRENT_LIST_DIR}/signal_loss.c
    ${CMAKE_CURRENT_LIST_DIR}/usb_link.c
    ${CMAKE_CURRENT_LIST_DIR}/w5500.c
)
target_include_directories(iridian_core PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_compile_features(iridian_core PUBLIC c_std_11)
target_compile_options(iridian_core PRIVATE -Wall -Wextra -Wconversion)
