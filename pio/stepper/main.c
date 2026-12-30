// ステッピングモーター (28BYJ-48 と ULN2003 の基板) を PIO と DMA で回す
// ボタンを押すと、加速して 1 回転し、減速して止まる。次に押すと逆に回る
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "stepper.pio.h"

#define PIN_COIL   2        // GP2〜5 が IN1〜IN4
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TURN       4096     // 1 回転の歩数 (磁石が 64 歩で 1 周、ギアが約 64 分の 1)
#define V_START    200      // 歩き出しの速さ (1 秒の歩数)
#define V_TOP      900      // 一番速いとき
#define ACCEL      1000     // 1 秒で増やす速さ
#define HOLD_US    100000   // 着いてから、コイルの電流を切るまで

static const uint8_t coil[8] = { 1, 3, 2, 6, 4, 12, 8, 9 };     // 1 つ、2 つ、1 つ… と順に入れる
static uint32_t move[TURN + 1];
static PIO pio = pio0;
static uint sm;
static int dma;
static uint now;            // 今、coil の何番目か

static void stepper_init(void) {
  sm = pio_claim_unused_sm(pio, true);
  uint off = pio_add_program(pio, &stepper_program);
  pio_sm_config c = stepper_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_COIL, 4);
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 1e6f);       // 1 命令 = 1 マイクロ秒
  for (uint p = PIN_COIL; p < PIN_COIL + 4; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_COIL, 4, true);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);

  dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma, &d, &pio->txf[sm], NULL, 0, false);
}

// n 歩目の次まで何マイクロ秒待つか。端から離れるほど速くし、V_TOP で頭打ちにする
static uint32_t interval(uint n, uint steps) {
  uint edge = n < steps - 1 - n ? n : steps - 1 - n;
  uint32_t v2 = V_START * V_START + 2 * ACCEL * edge;
  if (v2 > V_TOP * V_TOP) v2 = V_TOP * V_TOP;
  return (uint32_t)(1e6f / sqrtf((float)v2));
}

// 動きを全部表にしてから、DMA に渡す。渡したら CPU の仕事は終わり
static void stepper_move(uint steps, int dir) {
  for (uint n = 0; n < steps; n++) {
    now = (now + dir) & 7;
    uint32_t us = n == steps - 1 ? HOLD_US : interval(n, steps);
    move[n] = coil[now] | (us - 3) << 4;        // 1 歩に、待つ以外の 3 命令がかかる
  }
  move[steps] = 0;                              // コイルを全部切る。発熱を防ぐ
  dma_channel_transfer_from_buffer_now(dma, move, steps + 1);
}

int main(void) {
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  stepper_init();
  int dir = 1;
  while (true) {
    if (!gpio_get(PIN_BUTTON) && !dma_channel_is_busy(dma) && pio_sm_is_tx_fifo_empty(pio, sm)) {
      stepper_move(TURN, dir);
      dir = -dir;
    }
    sleep_ms(20);
  }
}
