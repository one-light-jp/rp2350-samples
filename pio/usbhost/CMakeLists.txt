cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(usb_host C CXX ASM)
pico_sdk_init()
add_subdirectory(Pico-PIO-USB)   # git clone したフォルダー

add_executable(usb_host main.c
  ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/hcd_pio_usb.c
  ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/dcd_pio_usb.c)
target_compile_definitions(usb_host PRIVATE PIO_USB_USE_TINYUSB)
target_include_directories(usb_host PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(usb_host pico_stdlib pico_multicore pico_pio_usb tinyusb_host)
pico_enable_stdio_uart(usb_host 1)
pico_add_extra_outputs(usb_host)
