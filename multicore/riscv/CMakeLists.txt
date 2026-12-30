cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(duel C CXX ASM)
pico_sdk_init()

add_executable(duel main.c)
target_compile_options(duel PRIVATE -ffp-contract=off)    # 小数の丸め方を、両方の CPU でそろえる
target_link_libraries(duel pico_stdlib pico_multicore)
pico_enable_stdio_usb(duel 1)
pico_add_extra_outputs(duel)
