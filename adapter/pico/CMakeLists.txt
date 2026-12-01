# The Neo-Pool link adapter for the Raspberry Pi Pico 2 W.
#   cmake -B build -DPICO_BOARD=pico2_w -DPICO_SDK_PATH=/path/to/pico-sdk adapter/pico
#   cmake --build build        -> build/npl_adapter.uf2
# The GitHub workflow (.github/workflows/adapter.yml) does exactly this on every change.
cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board")
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(npl_adapter C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(npl_adapter
    main.c
    ../bridge.c
    ../chan.c
    ../../src/link.c                 # the game's own link protocol: the same file, the same rules
)
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/..)
target_link_libraries(npl_adapter
    pico_stdlib
    pico_multicore
    pico_cyw43_arch_lwip_poll
    pico_lwip_mqtt                   # lwIP's MQTT client: the public message server
)
# lwIP's options for a small polled client
target_include_directories(npl_adapter PRIVATE ${CMAKE_CURRENT_LIST_DIR}/lwip)
pico_add_extra_outputs(npl_adapter)
pico_enable_stdio_usb(npl_adapter 1)
pico_enable_stdio_uart(npl_adapter 0)

