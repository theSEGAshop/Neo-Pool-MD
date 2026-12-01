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
