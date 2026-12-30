// 重い計算をしながら、LED を 0.25 秒ごとに点滅させる
// ボタンを押すたびに、「コア 1 つで両方」と「コア 2 つで分担」が切り替わる
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_CALC   6        // 計算が 1 回終わるたびに、ついたり消えたりする LED
#define PIN_BLINK  7        // 0.25 秒ごとに点滅させたい LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define BLINK_US   250000   // 点滅の間隔 (マイクロ秒)

static volatile bool two_cores = true;      // 点滅をコア 1 にまかせるか
static volatile bool pressed;

// 重い計算: limit より小さい素数を数える
static uint count_primes(uint limit) {
  uint count = 1;                           // 2 の分
  for (uint n = 3; n < limit; n += 2) {
    bool prime = true;
    for (uint d = 3; d * d <= n; d += 2) {
      if (n % d == 0) { prime = false; break; }
    }
    if (prime) count++;
  }
  return count;
}

// コア 1 の仕事: 時計を見て待ち、点滅させる。これだけ
static void core1_main(void) {
  absolute_time_t next = get_absolute_time();
  while (true) {
    next = delayed_by_us(next, BLINK_US);
    busy_wait_until(next);
    if (two_cores) gpio_xor_mask(1u << PIN_BLINK);
  }
}

// コア 1 つのとき: 計算の合間に時計を見て、時間が来ていたら点滅させる
static void blink_if_due(void) {
  static uint32_t last;
  if (time_us_32() - last < BLINK_US) return;
  last = time_us_32();
  gpio_xor_mask(1u << PIN_BLINK);
}

// 計算の途中でも、ボタンを押したことを覚えておく。50 ミリ秒以内のばたつきは無視する
static void on_button(uint pin, uint32_t events) {
  static uint32_t last;
  uint32_t now = time_us_32();
  if (now - last > 50000 && !gpio_get(pin)) pressed = true;
  last = now;
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_CALC | 1u << PIN_BLINK);
  gpio_set_dir_out_masked(1u << PIN_CALC | 1u << PIN_BLINK);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  gpio_set_irq_enabled_with_callback(PIN_BUTTON, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, true, on_button);

  multicore_launch_core1(core1_main);       // ここから、コア 1 も動き出す

  static const uint limit[4] = { 100000, 400000, 200000, 300000 };     // 計算の長さは、まちまち
  for (uint i = 0;; i = (i + 1) % 4) {
    uint32_t t = time_us_32();
    uint n = count_primes(limit[i]);
    gpio_xor_mask(1u << PIN_CALC);
    printf("%s: %u までに素数は %u 個、%lu ミリ秒\n", two_cores ? "2 コア" : "1 コア",
           limit[i], n, (unsigned long)(time_us_32() - t) / 1000);
    if (!two_cores) blink_if_due();
    if (pressed) {
      pressed = false;
      two_cores = !two_cores;
    }
  }
}
