// コア 1 がボタンを見張り、押した長さを FIFO でコア 0 に渡す
// コア 0 は、届いた順に、同じ長さだけ LED をつけて返す
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_REPLY  6        // コア 0 の返事の LED
#define PIN_NOW    7        // 押している間だけつく LED。コア 1 がすぐにつける
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define GAP_MS     200      // 返事と返事の間

// ボタンが level になって、10 ミリ秒続くまで待つ (ばたつきを数えない)
static void wait_button(bool level) {
  uint32_t t = time_us_32();
  while (time_us_32() - t < 10000) {
    if (gpio_get(PIN_BUTTON) != level) t = time_us_32();
  }
}

// コア 1 の仕事: 押した長さを測って、渡す
static void core1_main(void) {
  while (true) {
    wait_button(false);                         // 押すと 0 になる
    gpio_put(PIN_NOW, 1);
    uint32_t t = time_us_32();
    wait_button(true);
    gpio_put(PIN_NOW, 0);
    uint32_t ms = (time_us_32() - t) / 1000;

    if (multicore_fifo_wready()) {              // 空きがあるか
      multicore_fifo_push_blocking(ms);
    } else {
      printf("いっぱいなので、捨てました\n");
    }
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_set_dir_out_masked(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  multicore_launch_core1(core1_main);

  while (true) {
    uint32_t ms = multicore_fifo_pop_blocking();        // 届くまで眠って待つ
    printf("%lu ミリ秒\n", (unsigned long)ms);
    gpio_put(PIN_REPLY, 1);
    sleep_ms(ms);
    gpio_put(PIN_REPLY, 0);
    sleep_ms(GAP_MS);
  }
}
