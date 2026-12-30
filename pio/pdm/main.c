// ボイスレコーダー。ボタンを押している間に録音し、離すと再生する
#include <math.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "i2s.pio.h"
#include "pdm.pio.h"

#define PIN_BCLK  28        // アンプ。GP29 が LRC、GP30 が DATA
#define PIN_DATA  30
#define PIN_CLK   31        // マイクのクロック
#define PIN_MIC   45        // マイクのデータ
#define PIN_REC   16        // 録音ボタン
#define RATE      48000     // 1 秒の音の数
#define OVER      64        // 1 つの音を作るのに、新しく読むビット数
#define TAPS      1024      // 平均するビット数
#define FRAMES    256       // 1 回に作る音の数 = 5.3 ミリ秒
#define GAIN      16        // 話し声に合わせて大きくする倍率
#define SECONDS   3

#define BLOCK (FRAMES * OVER / 8)               // 1 回に届くバイト数
static uint8_t bits[2][BLOCK] __attribute__((aligned(BLOCK)));
static uint8_t work[TAPS / 8 - OVER / 8 + BLOCK];   // 前回の終わり + 今回の分
static int32_t table[TAPS / 8][256];            // 8 ビット分の答えを、先に計算しておく
static int16_t rec[RATE * SECONDS];
static int32_t dc;
static int mic_dma[2], out_dma;

// ---- 1 ビットの列を、16 ビットの音にする ----
// 中央を重く、端を軽くした平均。高い周波数の雑音だけが消える
static void make_table(void) {
  static float h[TAPS];
  float sum = 0;
  for (int i = 0; i < TAPS; i++) {
    float x = i - (TAPS - 1) / 2.0f, w = 2 * (float)M_PI * i / (TAPS - 1);
    float t = 2 * (float)M_PI * x * 20000 / (RATE * OVER);      // 20 kHz まで通す
    h[i] = sinf(t) / t * (0.42f - 0.5f * cosf(w) + 0.08f * cosf(2 * w));
    sum += h[i];
  }
  for (int k = 0; k < TAPS / 8; k++)
    for (int v = 0; v < 256; v++) {
      float s = 0;
      for (int b = 0; b < 8; b++) s += v & (0x80 >> b) ? h[k * 8 + b] : -h[k * 8 + b];
      table[k][v] = (int32_t)(s / sum * (1 << 24));
    }
}

static void __not_in_flash_func(to_pcm)(const uint8_t *in, int16_t *out) {
  const int keep = TAPS / 8 - OVER / 8;
  memcpy(work + keep, in, BLOCK);
  const uint8_t *p = work;
  for (int i = 0; i < FRAMES; i++, p += OVER / 8) {
    int32_t s = 0;
    for (int k = 0; k < TAPS / 8; k++) s += table[k][p[k]];
    dc += (s - dc) >> 10;                       // 0 からのずれを取り除く
    s = (s - dc) >> 9;                          // 24 ビット → 15 ビット
    s *= GAIN;
    out[i] = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
  }
  memmove(work, work + BLOCK, keep);
}

// ---- 用意 ----
static void setup_mic(PIO pio, uint sm) {
  uint off = pio_add_program(pio, &pdm_in_program);
  pio_sm_config c = pdm_in_program_get_default_config(off);
  sm_config_set_in_pins(&c, PIN_MIC);
  sm_config_set_sideset_pins(&c, PIN_CLK);
  sm_config_set_in_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (RATE * OVER * 2));   // 3.072 MHz
  pio_gpio_init(pio, PIN_CLK);
  pio_gpio_init(pio, PIN_MIC);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_CLK, 1, true);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_MIC, 1, false);
  pio_sm_init(pio, sm, off, &c);

  // 2 つの DMA が、2 つのバッファーへ交互に入れ続ける
  mic_dma[0] = dma_claim_unused_channel(true);
  mic_dma[1] = dma_claim_unused_channel(true);
  for (int i = 0; i < 2; i++) {
    dma_channel_config d = dma_channel_get_default_config(mic_dma[i]);
    channel_config_set_read_increment(&d, false);
    channel_config_set_write_increment(&d, true);
    channel_config_set_ring(&d, true, 11);      // 2^11 = 2048 バイトで先頭へ
    channel_config_set_bswap(&d, true);         // 早いビットを、先のバイトに置く
    channel_config_set_dreq(&d, pio_get_dreq(pio, sm, false));
    channel_config_set_chain_to(&d, mic_dma[1 - i]);
    dma_channel_configure(mic_dma[i], &d, bits[i], &pio->rxf[sm], BLOCK / 4, false);
  }
  dma_channel_start(mic_dma[0]);
  pio_sm_set_enabled(pio, sm, true);
}

static void setup_amp(PIO pio, uint sm) {
  uint off = pio_add_program(pio, &i2s_out_program);
  pio_sm_config c = i2s_out_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DATA, 1);
  sm_config_set_sideset_pins(&c, PIN_BCLK);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (RATE * 32 * 2));
  for (uint p = PIN_BCLK; p <= PIN_DATA; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_BCLK, 3, true);
  pio_sm_init(pio, sm, off + i2s_out_offset_start, &c);
  pio_sm_set_enabled(pio, sm, true);

  out_dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(out_dma);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_16);   // 同じ音が左右の両方に入る
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(out_dma, &d, &pio->txf[sm], rec, 0, false);
}

// 次のバッファーがいっぱいになるまで待つ
static const uint8_t *next_block(void) {
  static int turn;
  uint ch = mic_dma[turn];
  while (!(dma_hw->intr & (1u << ch))) tight_loop_contents();
  dma_hw->intr = 1u << ch;
  const uint8_t *p = bits[turn];
  turn ^= 1;
  return p;
}

static void setup_all(void) {
  gpio_init(PIN_REC);
  gpio_pull_up(PIN_REC);
  make_table();
  pio_set_gpio_base(pio0, 16);                  // GP16〜47 を使う
  setup_amp(pio0, 0);
  setup_mic(pio0, 1);
}

int main(void) {
  setup_all();
  static int16_t skip[FRAMES];
  while (true) {
    // ボタンを待つ間も変換を続け、マイクとフィルターを落ち着かせておく
    do to_pcm(next_block(), skip); while (gpio_get(PIN_REC));

    int n = 0;
    while (!gpio_get(PIN_REC) && n + FRAMES <= RATE * SECONDS) {
      to_pcm(next_block(), rec + n);
      n += FRAMES;
    }
    dma_channel_set_read_addr(out_dma, rec, false);
    dma_channel_set_trans_count(out_dma, n, true);          // 再生
    while (dma_channel_is_busy(out_dma)) next_block();      // 再生中の音は捨てる
    while (!gpio_get(PIN_REC)) next_block();                // 離すまで待つ
  }
}
