# Finds the Raspberry Pi Pico SDK.
#
# Either set PICO_SDK_PATH (environment variable or -DPICO_SDK_PATH=...) to
# a checkout of https://github.com/raspberrypi/pico-sdk, or configure with
# -DPICO_SDK_FETCH_FROM_GIT=ON to let CMake download it into the build folder.

if (DEFINED ENV{PICO_SDK_PATH} AND (NOT PICO_SDK_PATH))
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif ()

if (NOT PICO_SDK_PATH)
    if (PICO_SDK_FETCH_FROM_GIT)
        include(FetchContent)
        FetchContent_Declare(pico_sdk
            GIT_REPOSITORY https://github.com/raspberrypi/pico-sdk
            GIT_TAG 2.2.0
            GIT_SUBMODULES_RECURSE FALSE)
        message(STATUS "Downloading the Raspberry Pi Pico SDK")
        FetchContent_Populate(pico_sdk)
        set(PICO_SDK_PATH ${pico_sdk_SOURCE_DIR})
    else ()
        message(FATAL_ERROR
            "Pico SDK not found. Set PICO_SDK_PATH, or pass -DPICO_SDK_FETCH_FROM_GIT=ON.")
    endif ()
endif ()

get_filename_component(PICO_SDK_PATH "${PICO_SDK_PATH}" REALPATH BASE_DIR "${CMAKE_BINARY_DIR}")
if (NOT EXISTS ${PICO_SDK_PATH}/pico_sdk_init.cmake)
    message(FATAL_ERROR "'${PICO_SDK_PATH}' does not look like the Pico SDK.")
endif ()
set(PICO_SDK_PATH ${PICO_SDK_PATH} CACHE PATH "Path to the Raspberry Pi Pico SDK" FORCE)

include(${PICO_SDK_PATH}/pico_sdk_init.cmake)
