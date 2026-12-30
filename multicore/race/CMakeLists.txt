cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(race C CXX ASM)
pico_sdk_init()

add_executable(race main.c)
target_link_libraries(race pico_stdlib pico_multicore)
pico_enable_stdio_usb(race 1)
pico_add_extra_outputs(race)
