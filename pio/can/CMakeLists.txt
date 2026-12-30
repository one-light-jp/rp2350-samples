cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(can C CXX ASM)
pico_sdk_init()

add_executable(can main.c can.c)
pico_generate_pio_header(can ${CMAKE_CURRENT_LIST_DIR}/can.pio)
target_link_libraries(can pico_stdlib pico_multicore hardware_pio hardware_clocks)
pico_add_extra_outputs(can)
