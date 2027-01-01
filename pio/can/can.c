#include "can.h"
#include <string.h>
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "can.pio.h"

static PIO pio = pio0;
static const uint sm = 0;

static uint8_t box[8][128];                     // 届いたフレームの置き場。1 バイトに 1 ビット
static volatile uint box_in, box_out;
static uint8_t out[128];                        // 送るフレーム。1 バイトに 1 ビット
static volatile bool waiting;                   // 送りたいフレームがある

static enum { WAIT, IDLE, FRAME, TAIL, ERROR_FLAG, STOPPED } state = WAIT;
static int quiet, need = 11;                    // 続いた 1 の数と、必要な数
static int hold;                                // 失敗の多い人が、次に送り始めるのを待つビット数。受けることはできる
static uint8_t bit[128];                        // 受けたフレーム
static int n, total, run, last, sent = 1, tail, flag;
static uint32_t crc, recent;                    // recent = 最近の 32 ビット
static bool sending;
static int tx_errors, rx_errors;

static inline uint32_t crc_step(uint32_t c, int b) {
  c = c << 1 ^ ((c >> 14 ^ b) & 1 ? 0x4599 : 0);
  return c & 0x7fff;
}

static void __not_in_flash_func(wait_quiet)(int count) {
  state = WAIT; quiet = 0; need = count;
}

// まちがいを見つけた。0 を 6 個続けて送り、全員にこのフレームを捨ててもらう
static int __not_in_flash_func(fail)(bool count) {
  bool weak = tx_errors > 127 || rx_errors > 127;
  if (sending) { if (count || !weak) tx_errors += 8; }
  else if (rx_errors < 128) rx_errors++;
  weak = tx_errors > 127 || rx_errors > 127;
  if (tx_errors > 255) { state = STOPPED; return 1; }
  if (weak) { wait_quiet(16); hold = sending ? 8 : 0; return 1; }   // 失敗の多い人は、ほかの人の邪魔をしない
  state = ERROR_FLAG; flag = 6;
  return 0;
}

static void __not_in_flash_func(deliver)(void) {
  if (box_in - box_out >= 8) return;            // いっぱいなら捨てる
  memcpy(box[box_in & 7], bit, sizeof bit);     // 読み解くのは can_receive で
  __dmb();
  box_in++;
}

// 受けた 1 ビットを読み解き、次に送る 1 ビットを返す
static int __not_in_flash_func(on_bit)(int rx) {
  switch (state) {
  case WAIT:
    quiet = rx ? quiet + 1 : 0;
    if (quiet >= need) state = IDLE;
    return 1;

  case IDLE:
    if (rx) {
      if (!sent) { sending = true; return fail(true); }     // 0 を出したのに 1 だった
      if (hold) { hold--; return 1; }
      return !waiting;                          // 送りたければ、0 を出して始める
    }
    state = FRAME; sending = waiting && !hold; hold = 0;     // 0 が見えたら、フレームの始まり
    n = 1; bit[0] = 0; crc = 0; run = 1; last = 0; total = 128;
    return sending ? out[1] : 1;

  case FRAME:
    if (run == 5) {                             // 同じ値が 5 個続いたあとは、必ず逆のビット
      if (rx == last) return fail(true);
      last = rx; run = 1;
    } else {
      if (sending && rx != sent) {
        if (sent && n <= 12) sending = false;   // もっと優先度の高い人がいた。聞く側に回る
        else return fail(true);
      }
      run = rx == last ? run + 1 : 1; last = rx;
      bit[n++] = rx;
      crc = crc_step(crc, rx); recent = recent << 1 | rx;
      int h = bit[13] ? 39 : 19;
      if (n > 14 && n == h) {                   // 長さがわかった
        int d = recent & 15, r = bit[bit[13] ? 32 : 12];
        total = h + (r ? 0 : d > 8 ? 64 : d * 8) + 15;
      }
    }
    if (run == 5) return sending ? !last : 1;
    if (n == total) { state = TAIL; tail = 0; return 1; }
    return sending ? out[n] : 1;

  case TAIL:                                    // 区切り、返事、区切り、終わりの 1 が 7 個
    if (tail == 1) {
      if (sending && rx) return fail(false);    // だれも返事をくれない
    } else if (!rx && (tail < 9 || sending)) {    // 送る側は、最後の 1 ビットまで異議を聞く
      return fail(true);
    }
    tail++;
    if (tail == 1) return sending || crc;       // 正しく受けたら、返事の 0 を出す
    if (tail == 3 && crc && !sending) return fail(true);
    if (tail == 10) {
      if (sending) { waiting = false; if (tx_errors) tx_errors--; }
      else { deliver(); if (rx_errors) rx_errors--; }
      wait_quiet(2);
    }
    return 1;

  case ERROR_FLAG:
    if (--flag) return 0;
    wait_quiet(10); hold = sending && tx_errors > 127 ? 8 : 0;
    return 1;

  default:
    return 1;
  }
}

static void __not_in_flash_func(core1)(void) {
  pio_sm_put(pio, sm, 1);
  while (true) {
    sent = on_bit(pio_sm_get_blocking(pio, sm) & 1);
    pio_sm_put(pio, sm, sent);
  }
}

void can_start(uint pin_tx, uint pin_rx, uint bitrate) {
  pio_set_gpio_base(pio, pin_tx > 31 || pin_rx > 31 ? 16 : 0);        // GP32 以上も使えるようにする
  uint off = pio_add_program(pio, &can_bit_program);
  pio_sm_config c = can_bit_program_get_default_config(off);
  sm_config_set_out_pins(&c, pin_tx, 1);
  sm_config_set_in_pins(&c, pin_rx);
  sm_config_set_jmp_pin(&c, pin_rx);
  sm_config_set_out_shift(&c, true, true, 1);
  sm_config_set_in_shift(&c, false, true, 1);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (bitrate * 40));
  pio_sm_set_pins_with_mask64(pio, sm, 1ull << pin_tx, 1ull << pin_tx);
  pio_gpio_init(pio, pin_tx);
  pio_gpio_init(pio, pin_rx);
  gpio_pull_up(pin_rx);
  pio_sm_set_consecutive_pindirs(pio, sm, pin_tx, 1, true);
  pio_sm_set_consecutive_pindirs(pio, sm, pin_rx, 1, false);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);
  multicore_launch_core1(core1);
}

bool can_send(const can_frame *f) {
  if (waiting) return false;
  uint32_t head = (f->id & 0x7ff) << 7 | (uint32_t)f->remote << 6 | (f->len & 15), c = 0;
  int k = 0;
  for (int i = 18; i >= 0; i--) out[k++] = head >> i & 1;   // 始まりの 0、ID、種類、長さ
  if (!f->remote)
    for (int i = 0; i < f->len * 8; i++) out[k++] = f->data[i / 8] >> (7 - i % 8) & 1;
  for (int i = 0; i < k; i++) c = crc_step(c, out[i]);
  for (int i = 14; i >= 0; i--) out[k++] = c >> i & 1;
  __dmb();
  waiting = true;
  return true;
}

static uint32_t number(const uint8_t *b, int count) {
  uint32_t v = 0;
  while (count--) v = v << 1 | *b++;
  return v;
}

bool can_receive(can_frame *f) {
  if (box_in == box_out) return false;
  __dmb();
  const uint8_t *b = box[box_out & 7];
  f->ext = b[13];
  f->id = number(b + 1, 11);
  if (f->ext) f->id = f->id << 18 | number(b + 14, 18);
  f->remote = b[f->ext ? 32 : 12];
  b += f->ext ? 35 : 15;
  int d = number(b, 4);
  f->len = d > 8 ? 8 : d;
  for (int i = 0; i < 8; i++) f->data[i] = i < f->len && !f->remote ? number(b + 4 + i * 8, 8) : 0;
  __dmb();
  box_out++;
  return true;
}

bool can_stopped(void) { return state == STOPPED; }
