cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(motor C CXX ASM)
pico_sdk_init()

add_executable(motor main.c)
target_link_libraries(motor pico_stdlib pico_multicore hardware_spi)
pico_enable_stdio_usb(motor 1)
pico_add_extra_outputs(motor)
