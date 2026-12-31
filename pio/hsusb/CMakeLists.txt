cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(hsusb C CXX ASM)
pico_sdk_init()

add_executable(hsusb main.c ft1248.c)
pico_generate_pio_header(hsusb ${CMAKE_CURRENT_LIST_DIR}/ft1248.pio)
target_link_libraries(hsusb pico_stdlib hardware_pio hardware_dma)
pico_add_extra_outputs(hsusb)
