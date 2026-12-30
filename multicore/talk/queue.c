// fifo.c と同じことを、キューで行う。押した長さと、その前の間を組にして渡すので、リズムまで返せる
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/util/queue.h"

#define PIN_REPLY  6        // コア 0 の返事の LED
#define PIN_NOW    7        // 押している間だけつく LED。コア 1 がすぐにつける
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define GAP_MAX    1000     // 間は、長くても 1 秒にする

typedef struct {
  uint32_t gap_ms;          // 前に離してから、押すまで
  uint32_t on_ms;           // 押していた長さ
} press_t;

static queue_t box;         // 2 つのコアの間に置く箱

// ボタンが level になって、10 ミリ秒続くまで待つ (ばたつきを数えない)
static void wait_button(bool level) {
  uint32_t t = time_us_32();
  while (time_us_32() - t < 10000) {
    if (gpio_get(PIN_BUTTON) != level) t = time_us_32();
  }
}

// コア 1 の仕事: 間と長さを測って、渡す
static void core1_main(void) {
  uint32_t released = time_us_32();
  while (true) {
    wait_button(false);
    gpio_put(PIN_NOW, 1);
    uint32_t pushed = time_us_32();
    wait_button(true);
    gpio_put(PIN_NOW, 0);

    press_t p = { (pushed - released) / 1000, (time_us_32() - pushed) / 1000 };
    if (p.gap_ms > GAP_MAX) p.gap_ms = GAP_MAX;
    released = time_us_32();
    if (!queue_try_add(&box, &p)) printf("いっぱいなので、捨てました\n");
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_set_dir_out_masked(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  queue_init(&box, sizeof(press_t), 32);        // 32 個まで。コア 1 を起こす前に用意する
  multicore_launch_core1(core1_main);

  while (true) {
    press_t p;
    queue_remove_blocking(&box, &p);            // 届くまで眠って待つ
    printf("間 %lu、長さ %lu ミリ秒\n", (unsigned long)p.gap_ms, (unsigned long)p.on_ms);
    sleep_ms(p.gap_ms);
    gpio_put(PIN_REPLY, 1);
    sleep_ms(p.on_ms);
    gpio_put(PIN_REPLY, 0);
  }
}
