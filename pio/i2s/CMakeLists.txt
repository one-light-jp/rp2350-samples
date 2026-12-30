cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(piano C CXX ASM)
pico_sdk_init()

add_executable(piano main.c)
pico_generate_pio_header(piano ${CMAKE_CURRENT_LIST_DIR}/i2s.pio)
target_link_libraries(piano pico_stdlib hardware_pio hardware_dma hardware_irq hardware_clocks)
pico_add_extra_outputs(piano)
