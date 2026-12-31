cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(overclock C CXX ASM)
pico_sdk_init()

add_executable(overclock main.c)
target_link_libraries(overclock pico_stdlib pico_multicore hardware_adc hardware_clocks hardware_vreg hardware_watchdog)
pico_set_binary_type(overclock copy_to_ram)     # フラッシュの速さに左右されないよう、RAM で動かす
pico_enable_stdio_usb(overclock 1)
pico_enable_stdio_uart(overclock 0)
pico_add_extra_outputs(overclock)

add_executable(simple simple.c)
target_link_libraries(simple pico_stdlib hardware_clocks hardware_vreg hardware_sync hardware_psram)
pico_enable_stdio_usb(simple 1)
pico_add_extra_outputs(simple)
