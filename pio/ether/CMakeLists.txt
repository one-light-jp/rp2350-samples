cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(ether C CXX ASM)
pico_sdk_init()

add_executable(ether main.c rmii.c)
pico_generate_pio_header(ether ${CMAKE_CURRENT_LIST_DIR}/rmii.pio)
target_include_directories(ether PRIVATE ${CMAKE_CURRENT_LIST_DIR})     # lwipopts.h
target_link_libraries(ether pico_stdlib pico_unique_id hardware_pio hardware_dma
  pico_lwip_core pico_lwip_core4 pico_lwip_netif pico_lwip_arch)
pico_add_extra_outputs(ether)
