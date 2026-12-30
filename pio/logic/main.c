// PIO で作る論理回路。3 つの PIO に 1 つずつ入れて、同時に動かす
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "logic.pio.h"

// 入力は in から nin 本、出力は out から nout 本 (どちらも続きのピン)
static void start(PIO pio, const pio_program_t *prog, pio_sm_config c,
                  uint in, uint nin, uint out, uint nout) {
  pio_set_gpio_base(pio, 16);               // GP16〜47 を使う
  pio_add_program(pio, prog);               // .origin 0 なので、必ず 0 番地から入る
  sm_config_set_in_pins(&c, in);
  sm_config_set_in_pin_count(&c, nin);      // この本数だけを読む (RP2350 の機能)
  sm_config_set_sideset_pins(&c, out);
  for (uint i = 0; i < nout; i++) pio_gpio_init(pio, out + i);
  pio_sm_set_consecutive_pindirs(pio, 0, out, nout, true);
  pio_sm_init(pio, 0, 0, &c);
  pio_sm_set_enabled(pio, 0, true);
}

// ボタンは GND との間につなぐ。押すと 1 に見えるように、入力を反転する
static void button(uint pin) {
  gpio_init(pin);
  gpio_pull_up(pin);
  gpio_set_inover(pin, GPIO_OVERRIDE_INVERT);
}

static void setup_logic(void) {
  const uint buttons[] = { 16, 17, 18, 19, 22, 23 };
  for (int i = 0; i < 6; i++) button(buttons[i]);

  start(pio0, &and_gate_program,   and_gate_program_get_default_config(0),   16, 2, 32, 1);
  start(pio1, &half_adder_program, half_adder_program_get_default_config(0), 18, 2, 33, 2);
  start(pio2, &latch_program,      latch_program_get_default_config(0),      22, 3, 24, 1);   // 自分の出力 GP24 も読む
}

// LED の代わりに 7 セグ (入門編 2 の配線) で見るとき: 桁 2 と、点をつけておく。Q は桁 1 の点に出る
static void use_7seg(void) {
  const uint on[] = { 25, 39 };
  for (int i = 0; i < 2; i++) {
    gpio_init(on[i]);
    gpio_set_dir(on[i], GPIO_OUT);
    gpio_put(on[i], 1);
  }
}

int main(void) {
  setup_logic();
  use_7seg();
  while (true) tight_loop_contents();       // あとは CPU は何もしない
}
