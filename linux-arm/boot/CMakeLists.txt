cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(boot C CXX ASM)
pico_sdk_init()

add_executable(boot main.c)
target_link_libraries(boot pico_stdlib)
if (PICO_BOARD STREQUAL "rp2350b_board")
  target_link_libraries(boot hardware_psram pico_rand)
  target_compile_definitions(boot PRIVATE PICO_AUTO_DETECT_PSRAM_SIZE=1)   # PSRAM が載っているかを確かめてから使う
else()
  target_compile_definitions(boot PRIVATE PICO_FLASH_SIZE_BYTES=0x3f000)   # この後ろはデバイスツリーとカーネル
endif()
pico_enable_stdio_uart(boot 0)
pico_enable_stdio_usb(boot 0)
pico_add_extra_outputs(boot)
