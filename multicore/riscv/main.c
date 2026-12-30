// 同じプログラムを、Arm と RISC-V の両方で動かして、かかる時間を比べる
// ボタンを押すたびに、種目が変わる。Arm なら GP6、RISC-V なら GP7 の LED がつく
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_ARM    6        // Arm で動いているときの LED
#define PIN_RISCV  7        // RISC-V で動いているときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ

#ifdef __riscv              // コンパイラが、RISC-V 用のときだけ決めてくれる名前
  #define CPU     "RISC-V"
  #define PIN_LED PIN_RISCV
#else
  #define CPU     "Arm"
  #define PIN_LED PIN_ARM
#endif

enum { PRIME, FLOAT, BITS, JOBS };
static const char *const name[JOBS] = { "素数を数える（整数）", "マンデルブロ集合（小数）", "1 のビットを数える" };

// n が素数なら 1。割り算をくり返す
static uint32_t is_prime(uint32_t n) {
  for (uint32_t d = 3; d * d <= n; d += 2)
    if (n % d == 0) return 0;
  return 1;
}

// 1 点の計算。小数の掛け算と足し算をくり返し、何回で外へ出るかを返す
static uint32_t escape(float cx, float cy) {
  float x = 0, y = 0;
  uint32_t n = 0;
  for (; n < 50 && x * x + y * y < 4; n++) {
    float next = x * x - y * y + cx;
    y = 2 * x * y + cy;
    x = next;
  }
  return n;
}

// from から step おきに計算する。1 コアなら step は 1、2 コアなら 2
static uint32_t work(uint32_t what, uint32_t from, uint32_t step) {
  uint32_t sum = 0;
  switch (what) {
    case PRIME:                                     // 3 から 99999 までの奇数を調べる
      for (uint32_t i = from; i < 49999; i += step) sum += is_prime(3 + 2 * i);
      break;
    case FLOAT:                                     // 48 × 32 点
      for (uint32_t i = from; i < 48 * 32; i += step)
        sum += escape((float)(i % 48) / 16 - 2.25f, (float)(i / 48) / 12 - 1.25f);
      break;
    case BITS:
      for (uint32_t i = from; i < 200000; i += step) sum += (uint32_t)__builtin_popcount(i * 2654435761u);
      break;
  }
  return sum;
}

static void core1_main(void) {
  while (true) {
    uint32_t what = multicore_fifo_pop_blocking();      // コア 0 からの合図を待つ
    multicore_fifo_push_blocking(work(what, 1, 2));     // 奇数番目を計算して、答えを返す
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_ARM | 1u << PIN_RISCV);
  gpio_set_dir_out_masked(1u << PIN_ARM | 1u << PIN_RISCV);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  multicore_launch_core1(core1_main);

  for (uint32_t what = PRIME;; what = (what + 1) % JOBS) {
    gpio_put(PIN_LED, false);                           // 計算中は消す
    uint32_t t0 = time_us_32();
    uint32_t one = work(what, 0, 1);                    // 1 コアで全部
    uint32_t t1 = time_us_32();
    multicore_fifo_push_blocking(what);                 // 2 コアで半分ずつ
    uint32_t two = work(what, 0, 2);
    two += multicore_fifo_pop_blocking();
    uint32_t t2 = time_us_32();
    gpio_put(PIN_LED, one == two);                      // 2 つの答えが合ったら、つける

    printf("%s: %s 答え %lu / %lu、1 コア %lu、2 コア %lu マイクロ秒\n", CPU, name[what], (unsigned long)one,
           (unsigned long)two, (unsigned long)(t1 - t0), (unsigned long)(t2 - t1));

    while (gpio_get(PIN_BUTTON)) tight_loop_contents();     // 押されるまで待つ
    sleep_ms(20);
    while (!gpio_get(PIN_BUTTON)) tight_loop_contents();    // 離されるまで待つ
    sleep_ms(20);
  }
}
