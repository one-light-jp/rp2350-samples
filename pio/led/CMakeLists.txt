cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(led C CXX ASM)
pico_sdk_init()

add_executable(led main.c)
pico_generate_pio_header(led ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_link_libraries(led pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(led)
