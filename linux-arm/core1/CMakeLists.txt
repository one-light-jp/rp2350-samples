# コア 1 で動かすプログラム。できた .bin を romfs の /lib/core1 に入れる
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(core1 C CXX ASM)
pico_sdk_init()

function(core1_program name)            # core1_program(名前 ソース...)
  add_executable(${name} start.c ${ARGN})
  target_compile_definitions(${name} PRIVATE C1_NAME="${name}" PICO_PANIC_FUNCTION=c1_panic NDEBUG)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
  target_link_libraries(${name} pico_base_headers hardware_pio hardware_gpio hardware_sync)
  target_link_options(${name} PRIVATE -nostartfiles -Wl,--gc-sections -T${CMAKE_CURRENT_LIST_DIR}/core1.ld)
  add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}> ${name}.bin)
endfunction()

core1_program(led led.c)
pico_generate_pio_header(led ${CMAKE_CURRENT_LIST_DIR}/../../pio/led/ws2812.pio)     # PIO 特集「カラー LED」と同じ物
