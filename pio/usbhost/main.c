// USB キーボードで打った文字を、UART (GP0) に出す
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/clocks.h"
#include "pio_usb.h"
#include "tusb.h"

#define USB_DP_PIN 8    // D+ = GP8。D− は自動で次の GP9

static const uint8_t ascii[128][2] = { HID_KEYCODE_TO_ASCII };

// コア 1: USB ホスト専用
static void core1_main(void) {
  pio_usb_configuration_t cfg = PIO_USB_DEFAULT_CONFIG;
  cfg.pin_dp = USB_DP_PIN;
  tuh_configure(1, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &cfg);
  tuh_init(1);
  while (true) tuh_task();
}

int main(void) {
  set_sys_clock_khz(120000, true);   // 12 MHz の倍数にする
  stdio_init_all();
  printf("USB host start\n");
  multicore_launch_core1(core1_main);
  while (true) tight_loop_contents();  // コア 0 は自由に使える
}

// つながったとき
void tuh_hid_mount_cb(uint8_t dev, uint8_t idx, const uint8_t *desc, uint16_t len) {
  (void)desc; (void)len;
  printf("connected: address %u\n", dev);
  if (tuh_hid_interface_protocol(dev, idx) == HID_ITF_PROTOCOL_KEYBOARD)
    tuh_hid_receive_report(dev, idx);
}

// キーの状態が届いたとき
void tuh_hid_report_received_cb(uint8_t dev, uint8_t idx, const uint8_t *report, uint16_t len) {
  static uint8_t prev;
  const hid_keyboard_report_t *k = (const hid_keyboard_report_t *)report;
  if (len >= sizeof(*k)) {
    uint8_t key = k->keycode[0];
    bool shift = k->modifier & (KEYBOARD_MODIFIER_LEFTSHIFT | KEYBOARD_MODIFIER_RIGHTSHIFT);
    if (key && key != prev && key < 128) putchar(ascii[key][shift]);
    prev = key;
  }
  tuh_hid_receive_report(dev, idx);   // 次の報告を頼む
}
