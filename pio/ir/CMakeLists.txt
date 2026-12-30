cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(ir C CXX ASM)
pico_sdk_init()

add_executable(ir main.c)
pico_generate_pio_header(ir ${CMAKE_CURRENT_LIST_DIR}/ir.pio)
target_link_libraries(ir pico_stdlib hardware_pio hardware_clocks)
pico_add_extra_outputs(ir)
