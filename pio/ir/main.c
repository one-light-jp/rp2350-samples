// 赤外線リモコン (NEC 方式) を、送って、受ける
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "ir.pio.h"

#define PIN_TX   12         // 赤外線 LED のトランジスタへ
#define PIN_RX   13         // 受光モジュールの OUT
#define PIN_KEY  16         // GP16〜23 がボタン。命令 0〜7 を送る
#define KEYS     8
#define ADDRESS  0x35       // このリモコンの番号。家の機器と重ならない値にする

static PIO pio = pio0;
static uint tx, rx;

// ---- 送る ----
static uint32_t queue[40];
static int put, taken;

static void ir_put(uint mark, uint space) {     // 38 kHz の回数で指定する
  queue[put++] = (space - 1) << 16 | (mark - 1);
}

// PIO に空きがある分だけ渡す。待たないので、その間も受信できる
static void ir_pump(void) {
  while (taken < put && !pio_sm_is_tx_fifo_full(pio, tx)) pio_sm_put(pio, tx, queue[taken++]);
  if (taken == put) taken = put = 0;
}

static void ir_send(uint8_t address, uint8_t command) {
  uint32_t bits = address | (uint8_t)~address << 8 | command << 16 | (uint32_t)(uint8_t)~command << 24;
  ir_put(342, 171);                             // 始まり: 9 ミリ秒光らせ、4.5 ミリ秒休む
  for (int i = 0; i < 32; i++) ir_put(21, bits >> i & 1 ? 64 : 21);       // 休みが長ければ 1
  ir_put(21, 21);                               // 終わり
}

static void ir_send_repeat(void) {              // 押し続けている間は、短い合図だけを送る
  ir_put(342, 86);
  ir_put(21, 21);
}

// ---- 受ける ----
typedef enum { IR_NONE, IR_PRESS, IR_REPEAT } ir_event_t;

// 長さ 1 つ (10 マイクロ秒単位) を渡す。1 回分がそろったら IR_PRESS を返す
static ir_event_t ir_feed(uint32_t w, uint8_t *address, uint8_t *command) {
  static uint32_t bits;
  static int n = -1;                            // -1 = 始まりを待っている
  if (w > 1250 && w < 1450) { n = 0; bits = 0; return IR_NONE; }          // 13.5 ミリ秒 = 始まり
  if (w > 1050 && w < 1200) { n = -1; return IR_REPEAT; }                 // 11.25 ミリ秒 = 押し続け
  if (n < 0) return IR_NONE;
  bool one = w > 190 && w < 260, zero = w > 80 && w < 145;                // 2.25 か 1.125 ミリ秒
  if (!one && !zero) { n = -1; return IR_NONE; }
  bits |= (uint32_t)one << n;
  if (++n < 32) return IR_NONE;
  n = -1;
  *address = bits;
  *command = bits >> 16;
  bool ok = (uint8_t)(bits >> 8) == (uint8_t)~*address && bits >> 24 == (uint8_t)~*command;
  return ok ? IR_PRESS : IR_NONE;               // 反転した値と合わなければ捨てる
}

static void ir_init(void) {
  tx = pio_claim_unused_sm(pio, true);
  uint off = pio_add_program(pio, &ir_tx_program);
  pio_sm_config c = ir_tx_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_TX);
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / (38000.0f * 12));      // 12 命令で 1 周期
  pio_gpio_init(pio, PIN_TX);
  pio_sm_set_consecutive_pindirs(pio, tx, PIN_TX, 1, true);
  pio_sm_init(pio, tx, off, &c);
  pio_sm_set_enabled(pio, tx, true);

  rx = pio_claim_unused_sm(pio, true);
  off = pio_add_program(pio, &ir_rx_program);
  c = ir_rx_program_get_default_config(off);
  sm_config_set_jmp_pin(&c, PIN_RX);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 300e3f);   // 3 命令で 10 マイクロ秒
  pio_gpio_init(pio, PIN_RX);
  gpio_pull_up(PIN_RX);
  pio_sm_set_consecutive_pindirs(pio, rx, PIN_RX, 1, false);
  pio_sm_init(pio, rx, off, &c);
  pio_sm_set_enabled(pio, rx, true);
}

int main(void) {
  stdio_init_all();
  for (uint p = PIN_KEY; p < PIN_KEY + KEYS; p++) {
    gpio_init(p);
    gpio_pull_up(p);
  }
  ir_init();
  int held = -1;
  uint64_t next = 0;
  while (true) {
    int key = -1;
    for (int k = 0; k < KEYS; k++) if (!gpio_get(PIN_KEY + k)) key = k;
    uint64_t now = time_us_64();
    if (now >= next && key >= 0 && !put) {
      if (key != held) ir_send(ADDRESS, key);
      else ir_send_repeat();
      next = now + 110000;                      // 次は 110 ミリ秒あと
      held = key;
    }
    if (key < 0) held = -1;
    ir_pump();

    uint8_t address, command;
    while (!pio_sm_is_rx_fifo_empty(pio, rx)) {
      ir_event_t e = ir_feed(pio_sm_get(pio, rx), &address, &command);
      if (e == IR_PRESS) printf("address %02x  command %02x\n", address, command);
      if (e == IR_REPEAT) printf("repeat\n");
    }
  }
}
