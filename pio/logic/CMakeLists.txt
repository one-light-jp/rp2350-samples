cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(logic C CXX ASM)
pico_sdk_init()

add_executable(logic main.c)
pico_generate_pio_header(logic ${CMAKE_CURRENT_LIST_DIR}/logic.pio)
target_link_libraries(logic pico_stdlib hardware_pio)
pico_add_extra_outputs(logic)
