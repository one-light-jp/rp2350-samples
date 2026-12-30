// 2 つのコアで、同じ数に 1 を 100 万回ずつ足す。答えは 200 万になるはず
// ボタンを押すたびに、足し方が変わる。合えば GP6 の LED、合わなければ GP7 の LED がつく
#include <stdatomic.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/critical_section.h"
#include "pico/multicore.h"

#define PIN_OK     6        // 答えが合ったときの LED
#define PIN_BAD    7        // 合わなかったときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TIMES      1000000  // コア 1 つが足す回数

enum { PLAIN, LOCK, ATOMIC, SPLIT, WAYS };
static const char *const name[WAYS] = { "そのまま", "鍵をかける", "割り込めない足し算", "別々に数える" };

static volatile uint32_t count;             // 2 つのコアが足していく数
static atomic_uint atomic_count;            // 割り込めない足し算で使う数
static critical_section_t lock;             // 鍵

// 両方のコアが、これを同時に動かす
static void add_many(uint way) {
  volatile uint32_t mine = 0;               // 自分だけの数
  for (uint i = 0; i < TIMES; i++) {
    switch (way) {
      case PLAIN:
        count++;                            // 読む、足す、書く、の 3 つに分かれる
        break;
      case LOCK:
        critical_section_enter_blocking(&lock);     // 鍵が空くまで待って、かける
        count++;
        critical_section_exit(&lock);               // 外す
        break;
      case ATOMIC:
        atomic_fetch_add(&atomic_count, 1);
        break;
      case SPLIT:
        mine++;
        break;
    }
  }
  if (way == SPLIT) {                       // 最後に 1 回だけ、鍵をかけて合わせる
    critical_section_enter_blocking(&lock);
    count += mine;
    critical_section_exit(&lock);
  }
}

// コア 1 の仕事: 合図が来たら足し、終わったら知らせる
static void core1_main(void) {
  while (true) {
    uint32_t way = multicore_fifo_pop_blocking();
    add_many(way);
    multicore_fifo_push_blocking(way);
  }
}

static void run(uint way) {
  count = 0;
  atomic_count = 0;
  uint32_t t = time_us_32();
  multicore_fifo_push_blocking(way);        // コア 1 に合図を送り、
  add_many(way);                            // 自分も同時に足す
  multicore_fifo_pop_blocking();            // コア 1 が終わるのを待つ
  t = time_us_32() - t;

  uint32_t answer = way == ATOMIC ? atomic_count : count;
  bool ok = answer == 2 * TIMES;
  gpio_put(PIN_OK, ok);
  gpio_put(PIN_BAD, !ok);
  printf("%s: %lu (%ld)、%lu ミリ秒\n", name[way], (unsigned long)answer,
         (long)(answer - 2 * TIMES), (unsigned long)t / 1000);
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_OK | 1u << PIN_BAD);
  gpio_set_dir_out_masked(1u << PIN_OK | 1u << PIN_BAD);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  critical_section_init(&lock);
  multicore_launch_core1(core1_main);

  for (uint way = PLAIN;; way = (way + 1) % WAYS) {
    run(way);
    while (gpio_get(PIN_BUTTON)) tight_loop_contents();     // 押されるまで待つ
    sleep_ms(20);
    while (!gpio_get(PIN_BUTTON)) tight_loop_contents();    // 離されるまで待つ
    sleep_ms(20);
  }
}
