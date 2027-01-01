cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
# FreeRTOS-Kernel V11.3.4 のフォルダー。この中に、RP2350 の 2 つのコアで動かすための部分が入っている
include($ENV{FREERTOS_KERNEL_PATH}/portable/ThirdParty/Community-Supported-Ports/GCC/RP2350_ARM_NTZ/FreeRTOS_Kernel_import.cmake)
project(freertos C CXX ASM)
pico_sdk_init()

add_executable(freertos main.c)
target_include_directories(freertos PRIVATE ${CMAKE_CURRENT_LIST_DIR})      # FreeRTOSConfig.h
target_link_libraries(freertos pico_stdlib FreeRTOS-Kernel-Heap4)
pico_enable_stdio_usb(freertos 1)
pico_enable_stdio_uart(freertos 0)
pico_add_extra_outputs(freertos)
