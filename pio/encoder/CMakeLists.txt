cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(encoder C CXX ASM)
pico_sdk_init()

add_executable(encoder main.c)
pico_generate_pio_header(encoder ${CMAKE_CURRENT_LIST_DIR}/encoder.pio)
target_link_libraries(encoder pico_stdlib hardware_pio hardware_clocks)
pico_add_extra_outputs(encoder)
