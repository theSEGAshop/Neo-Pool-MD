cmake_minimum_required(VERSION 3.13)

# The Neo-Pool link adapter for the Raspberry Pi Pico 2 W (RP2350) or the original Pico W (RP2040), both with
# the CYW43439 Wi-Fi chip. One build per board; the settings live in the last 4 KB of the board's flash (4 MB on
# a Pico 2 W, 2 MB on a Pico W: config.h takes it from the board header) and the page builds a UF2 for either.
#   cmake -B build       -DPICO_BOARD=pico2_w -DPICO_SDK_PATH=/path/to/pico-sdk adapter/pico   -> npl_adapter.uf2
#   cmake -B build-picow -DPICO_BOARD=pico_w  -DPICO_SDK_PATH=/path/to/pico-sdk adapter/pico   -> (rename to npl_adapter_picow.uf2)
set(PICO_BOARD pico2_w CACHE STRING "Board")
if (NOT PICO_BOARD STREQUAL "pico2_w" AND NOT PICO_BOARD STREQUAL "pico_w")
    message(FATAL_ERROR "PICO_BOARD is '${PICO_BOARD}' (from an old build folder's cache?): this firmware needs pico2_w or pico_w. Delete the build folder or pass -DPICO_BOARD=pico2_w")
endif()
if (DEFINED ENV{PICO_SDK_PATH} AND NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(npl_adapter C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(npl_adapter
    main.c
    ../bridge.c
    ../chan.c
    ../npl_sec.c
    ../../src/link.c
)
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/..)
target_link_libraries(npl_adapter
    pico_stdlib
    pico_bootrom
    pico_multicore
    hardware_pwm
    pico_cyw43_arch_lwip_poll
    pico_lwip_mqtt
)
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR}/lwip)

pico_enable_stdio_usb(npl_adapter 1)
pico_enable_stdio_uart(npl_adapter 0)

pico_add_extra_outputs(npl_adapter)

set(NPL_FW_BUILD "local" CACHE STRING "Build name printed at power-on (the workflow passes the commit)")
target_compile_definitions(npl_adapter PRIVATE NPL_FW_BUILD="${NPL_FW_BUILD}")
