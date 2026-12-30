cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(seg7 C CXX ASM)
pico_sdk_init()

add_executable(seg7 main.c)
pico_generate_pio_header(seg7 ${CMAKE_CURRENT_LIST_DIR}/seg7.pio)
target_link_libraries(seg7 pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(seg7)
