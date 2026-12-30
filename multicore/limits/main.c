// 2 つのコアで同じ量の仕事をして、1 コアの何倍の量が進むかを測る
// ボタンを押すたびに、仕事が変わる。1.8 倍以上なら GP6、それより遅ければ GP7 の LED をつける
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/critical_section.h"
#include "pico/flash.h"
#include "pico/multicore.h"
#include "hardware/flash.h"

#define PIN_FAST   6        // 速くなったときの LED
#define PIN_SLOW   7        // 速くならないときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TIMES      800000   // コア 1 つが、くり返す回数
#define SAVE_AT    (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)     // 書き込む場所。フラッシュの最後の 4 KB

enum { CALC, SAME, APART, FLASH, LOCKED, WATCH, JOBS };
static const char *const name[JOBS] = {
  "計算だけ", "RAM の同じ区画を読む", "RAM の別の区画を読む", "フラッシュを飛び飛びに読む", "1 つの鍵を取り合う", "フラッシュに書く"
};

static volatile uint32_t table[128] __attribute__((aligned(16)));   // 番地が 4 進むと、次の区画に移る。区画は 4 つ
static critical_section_t lock;
static volatile uint32_t count;

// コア 1 への合図。フラッシュに書くとき、SDK が FIFO を使うので、ここでは変数で伝える
static volatile uint32_t job, order, finished;
static volatile bool watching;
static volatile uint32_t longest;           // コア 1 が止まっていた、一番長い時間

// 1 つのコアの仕事。両方のコアが、同じ量をこなす
static __force_inline void work(uint what, uint core) {
  uint32_t x = core + 1;
  switch (what) {
    case CALC:
      for (uint i = 0; i < TIMES; i++) {
        x = x * 1664525 + 1013904223;
        __asm volatile("" : "+r"(x));             // 計算が省かれないようにする
      }
      break;
    case SAME:
    case APART: {
      volatile uint32_t *p = table + (what == APART ? core : 0);
      for (uint i = 0; i < TIMES / 32; i++) {
        #pragma GCC unroll 32                       // 読む命令を 32 個並べて、休まず読む
        for (uint k = 0; k < 128; k += 4) p[k];     // 16 番地ずつ進むと、いつも同じ区画になる
      }
      break;
    }
    case FLASH:
      for (uint i = 0; i < TIMES / 16; i++) {       // 1 MB の中から、でたらめな場所を読む
        x = x * 1664525 + 1013904223;
        *(volatile uint32_t *)(XIP_BASE + (x >> 12 & ~3u));
      }
      break;
    case LOCKED:
      for (uint i = 0; i < TIMES / 16; i++) {
        critical_section_enter_blocking(&lock);
        count++;
        critical_section_exit(&lock);
      }
      break;
    case WATCH:                                     // 時計を見続け、飛んだ時間を調べる
      longest = 0;
      for (uint32_t last = time_us_32(); watching;) {
        uint32_t now = time_us_32();
        if (now - last > longest) longest = now - last;
        last = now;
      }
      break;
  }
}

// 命令を読む場所が重ならないように、コアごとに別の小さな RAM（各 4 KB）に置く
static void __noinline __scratch_y("work0") work0(uint what) { work(what, 0); }
static void __noinline __scratch_x("work1") work1(uint what) { work(what, 1); }

static void core1_main(void) {
  flash_safe_execute_core_init();           // フラッシュに書く間、SDK がこのコアを止められるようにする
  for (uint32_t seen = 0;;) {
    while (order == seen) tight_loop_contents();
    seen = order;
    work1(job);
    finished = seen;
  }
}

static uint32_t measure(uint what, bool both) {
  uint32_t t = time_us_32();
  job = what;
  if (both) order++;
  work0(what);
  while (finished != order) tight_loop_contents();
  return time_us_32() - t;
}

// この中を動かしている間、コア 1 は止まり、割り込みも入らない
static void save(void *data) {
  flash_range_erase(SAVE_AT, FLASH_SECTOR_SIZE);
  flash_range_program(SAVE_AT, data, FLASH_PAGE_SIZE);
}

static bool run_write(void) {
  static uint8_t data[FLASH_PAGE_SIZE];
  data[0]++;
  watching = true;
  job = WATCH;
  order++;                                  // コア 1 に、時計を見張らせる
  sleep_ms(10);
  int result = flash_safe_execute(save, data, 1000);
  sleep_ms(10);
  watching = false;
  while (finished != order) tight_loop_contents();
  bool ok = result == PICO_OK && !memcmp((const void *)(XIP_BASE + SAVE_AT), data, sizeof data);
  printf("%s: %s。コア 1 は %lu マイクロ秒 止まった\n", name[WATCH], ok ? "成功" : "失敗", (unsigned long)longest);
  return longest < 100;
}

static bool run(uint what) {
  uint32_t one = measure(what, false), two = measure(what, true);
  uint32_t speed = 200 * one / two;         // 2 倍の量をこなしたので、2 を掛ける
  printf("%s: 1 コア %lu、2 コア %lu マイクロ秒。%lu.%02lu 倍\n", name[what], (unsigned long)one,
         (unsigned long)two, (unsigned long)speed / 100, (unsigned long)speed % 100);
  return speed >= 180;
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_FAST | 1u << PIN_SLOW);
  gpio_set_dir_out_masked(1u << PIN_FAST | 1u << PIN_SLOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  critical_section_init(&lock);
  multicore_launch_core1(core1_main);

  for (uint what = CALC;; what = (what + 1) % JOBS) {
    bool fast = what == WATCH ? run_write() : run(what);
    gpio_put(PIN_FAST, fast);
    gpio_put(PIN_SLOW, !fast);
    while (gpio_get(PIN_BUTTON)) tight_loop_contents();     // 押されるまで待つ
    sleep_ms(20);
    while (!gpio_get(PIN_BUTTON)) tight_loop_contents();    // 離されるまで待つ
    sleep_ms(20);
  }
}
