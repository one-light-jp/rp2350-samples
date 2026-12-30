// ロータリーエンコーダを PIO で数える。CPU が 0.5 秒寝ていても、数え落とさない
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "encoder.pio.h"

#define PIN_AB    14        // GP14 が A、GP15 が B
#define PIN_PUSH  23        // 軸の押しボタン。押すと 0 に戻る
#define PER_CLICK 4         // カチッと 1 つ回すと、4 回変わる (1 周 20 目盛り、20 パルスなどの品)

static PIO pio = pio0;
static uint sm;

static void encoder_init(void) {
  sm = pio_claim_unused_sm(pio, true);
  pio_add_program(pio, &encoder_program);       // 表を使うので、必ず 0 番地から置く
  pio_sm_config c = encoder_program_get_default_config(0);
  sm_config_set_in_pins(&c, PIN_AB);
  sm_config_set_in_shift(&c, false, false, 32);
  for (uint p = PIN_AB; p < PIN_AB + 2; p++) {
    pio_gpio_init(pio, p);
    gpio_pull_up(p);
  }
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_AB, 2, false);
  sleep_ms(1);                                  // プルアップで線が 1 になるのを待つ
  pio_sm_init(pio, sm, encoder_offset_same, &c);
  pio_sm_exec(pio, sm, pio_encode_mov(pio_y, pio_pins));      // 今の A・B から始める
  pio_sm_exec(pio, sm, pio_encode_set(pio_x, 0));
  pio_sm_set_enabled(pio, sm, true);
}

// 今の数。待たずに、いつでも読める
static int32_t encoder_count(void) {
  return pio->rxf_putget[sm][0];
}

int main(void) {
  stdio_init_all();
  gpio_init(PIN_PUSH);
  gpio_pull_up(PIN_PUSH);
  encoder_init();
  int32_t zero = 0, last = -1;
  while (true) {
    int32_t n = encoder_count();
    if (!gpio_get(PIN_PUSH)) zero = n;
    int32_t click = (n - zero + PER_CLICK / 2) >> 2;          // 4 回の変化で 1 目盛り
    if (click != last) printf("%ld\n", (long)click);
    last = click;
    sleep_ms(500);                              // わざと寝る。その間も PIO が数えている
  }
}
