#pragma once
#define CFG_TUSB_OS          OPT_OS_PICO
#define CFG_TUH_ENABLED      1
#define CFG_TUH_RPI_PIO_USB  1   // PIO のホストを使う
#define CFG_TUH_HUB          1
#define CFG_TUH_DEVICE_MAX   4
#define CFG_TUH_HID          4
#define CFG_TUH_ENUMERATION_BUFSIZE 256
