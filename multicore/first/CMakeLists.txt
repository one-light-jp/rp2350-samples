cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(two_cores C CXX ASM)
pico_sdk_init()

add_executable(two_cores main.c)
target_link_libraries(two_cores pico_stdlib pico_multicore)
pico_enable_stdio_usb(two_cores 1)
pico_add_extra_outputs(two_cores)
