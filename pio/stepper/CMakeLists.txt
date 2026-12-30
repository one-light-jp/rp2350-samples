cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(stepper C CXX ASM)
pico_sdk_init()

add_executable(stepper main.c)
pico_generate_pio_header(stepper ${CMAKE_CURRENT_LIST_DIR}/stepper.pio)
target_link_libraries(stepper pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(stepper)
