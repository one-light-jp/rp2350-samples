// 2 台のボードを CAN でつなぐ。ボタンを押すと、相手の LED がつく
// 同じプログラムを 2 台に書き込み、片方だけ GP17 を GND につなぐ (ボタンなら、押しながら RESET)
#include <stdio.h>
#include "pico/stdlib.h"
#include "can.h"

#define PIN_TX      10      // トランシーバーの TXD (D)
#define PIN_RX      11      // トランシーバーの RXD (R)
#define PIN_BUTTON  16
#define PIN_LED     32
#define PIN_ID      17
#define PIN_DIGIT   24      // 7 セグで代用するときの桁 1。LED をつなぐなら使わない

int main(void) {
  stdio_init_all();
  gpio_init(PIN_LED);
  gpio_set_dir(PIN_LED, GPIO_OUT);
  gpio_init(PIN_DIGIT);
  gpio_set_dir(PIN_DIGIT, GPIO_OUT);
  gpio_put(PIN_DIGIT, 1);
  gpio_init(PIN_BUTTON); gpio_pull_up(PIN_BUTTON);
  gpio_init(PIN_ID);     gpio_pull_up(PIN_ID);
  sleep_ms(1);
  uint32_t me = gpio_get(PIN_ID) ? 0x100 : 0x200;     // 小さいほうが優先

  can_start(PIN_TX, PIN_RX, 250000);
  absolute_time_t next = get_absolute_time();
  uint8_t count = 0;
  while (true) {
    can_frame f;
    if (time_reached(next)) {                   // 0.05 秒ごとに、ボタンの様子を送る
      next = delayed_by_ms(next, 50);
      f = (can_frame){ .id = me, .len = 2, .data = { !gpio_get(PIN_BUTTON), count } };
      if (can_send(&f)) count++;
    }
    while (can_receive(&f)) {
      if (f.id == (me ^ 0x300) && f.len == 2) gpio_put(PIN_LED, f.data[0]);
      printf("%03lx [%d] %02x %02x\n", f.id, f.len, f.data[0], f.data[1]);
    }
    if (can_stopped()) { printf("CAN stopped\n"); sleep_ms(1000); }
  }
}
