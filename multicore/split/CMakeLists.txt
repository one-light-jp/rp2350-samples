cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(half C CXX ASM)
pico_sdk_init()

add_executable(half main.c)
target_link_libraries(half pico_stdlib pico_multicore hardware_spi)
pico_enable_stdio_usb(half 1)
pico_add_extra_outputs(half)
