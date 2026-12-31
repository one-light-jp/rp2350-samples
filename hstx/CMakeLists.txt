cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(hstx C CXX ASM)
pico_sdk_init()

add_executable(hstx main.c dvi.c)
target_compile_options(hstx PRIVATE -O2 -Wall)
target_link_libraries(hstx pico_stdlib hardware_dma)
pico_add_extra_outputs(hstx)
