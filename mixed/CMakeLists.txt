cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(mixed C CXX ASM)
pico_sdk_init()

option(STDIO_USB "文字を USB に出す" ON)
add_executable(mixed main.c)
target_compile_options(mixed PRIVATE -ffp-contract=off)     # 小数の計算を、RISC-V 側とまったく同じ手順にする
target_link_libraries(mixed pico_stdlib pico_multicore)
if (STDIO_USB)
	pico_enable_stdio_usb(mixed 1)
endif()
pico_add_extra_outputs(mixed)
