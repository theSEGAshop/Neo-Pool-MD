cmake_minimum_required(VERSION 3.13)

# The Neo-Pool link adapter for the Raspberry Pi Pico 2 W (RP2350 + CYW43439). A plain Pico W (RP2040, 2 MB
# flash) will NOT work: the settings live at the end of 4 MB and the page builds RP2350 UF2s.
#   cmake -B build -DPICO_BOARD=pico2_w -DPICO_SDK_PATH=/path/to/pico-sdk adapter/pico
set(PICO_BOARD pico2_w CACHE STRING "Board")
if (NOT PICO_BOARD STREQUAL "pico2_w")
    message(FATAL_ERROR "PICO_BOARD is '${PICO_BOARD}' (from an old build folder's cache?): this firmware needs pico2_w. Delete the build folder or pass -DPICO_BOARD=pico2_w")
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
    ../../src/link.c
)
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/..)
target_link_libraries(npl_adapter
    pico_stdlib
    pico_multicore
    pico_cyw43_arch_lwip_poll
    pico_lwip_mqtt
)
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR}/lwip)

pico_enable_stdio_usb(npl_adapter 1)
pico_enable_stdio_uart(npl_adapter 0)

pico_add_extra_outputs(npl_adapter)
