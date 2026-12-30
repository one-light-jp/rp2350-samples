// 8 つのボタンで鳴らす電子ピアノ。音は I2S でアンプ (MAX98357A) へ送る
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "i2s.pio.h"

#define PIN_BCLK  28        // 次の GP29 が LRC
#define PIN_DATA  30
#define PIN_KEY   16        // GP16〜23 がド〜高いド
#define KEYS      8
#define RATE      48000     // 1 秒に送る音の数
#define FRAMES    256       // 1 つのバッファー = 5.3 ミリ秒
#define PEAK      3500      // 1 音の大きさ。8 音重ねても 32767 を超えない

// 1 語に右 16 ビットと左 16 ビット。DMA が先頭へ戻れるように、大きさにそろえて置く
static uint32_t buf[2][FRAMES] __attribute__((aligned(FRAMES * 4)));
static int dma[2];

static int16_t wave[1024];                      // 波 1 周期分
static struct { uint32_t pos, step; int32_t level; bool down, attack; } key[KEYS];

// ---- 音を作る ----
static void __not_in_flash_func(fill)(uint32_t *out) {
  for (int k = 0; k < KEYS; k++) {
    bool now = gpio_get(PIN_KEY + k);
    if (now && !key[k].down) key[k].attack = true;
    key[k].down = now;
  }
  for (int i = 0; i < FRAMES; i++) {
    int32_t sum = 0;
    for (int k = 0; k < KEYS; k++) {
      int32_t v = key[k].level;                 // 今の大きさ (0〜2^24)
      if (key[k].attack) {                      // 押した直後は、なめらかに大きく
        v += ((1 << 24) - v) >> 6;
        if (v > 16000000) key[k].attack = false;
      } else {                                  // あとは小さくなる。離すと早く消える
        v -= v >> (key[k].down ? 15 : 12);
      }
      key[k].level = v;
      key[k].pos += key[k].step;
      sum += wave[key[k].pos >> 22] * (v >> 10) >> 14;
    }
    out[i] = (uint32_t)sum << 16 | (sum & 0xffff);   // 左右に同じ音
  }
}

// 片方のバッファーを送り終わるたびに呼ばれる。その間は、もう片方が鳴っている
static void __not_in_flash_func(on_dma)(void) {
  for (int i = 0; i < 2; i++) {
    if (!dma_channel_get_irq0_status(dma[i])) continue;
    dma_channel_acknowledge_irq0(dma[i]);
    fill(buf[i]);
  }
}

// ---- 用意 ----
static void setup_i2s(void) {
  PIO pio = pio0;
  uint sm = 0;
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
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

  // 2 つの DMA が交互に送る。終わると自動で相手に替わり、読む場所は先頭に戻る
  dma[0] = dma_claim_unused_channel(true);
  dma[1] = dma_claim_unused_channel(true);
  for (int i = 0; i < 2; i++) {
    dma_channel_config d = dma_channel_get_default_config(dma[i]);
    channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
    channel_config_set_ring(&d, false, 10);     // 2^10 = 1024 バイトで先頭へ
    channel_config_set_chain_to(&d, dma[1 - i]);
    dma_channel_configure(dma[i], &d, &pio->txf[sm], buf[i], FRAMES, false);
    dma_channel_set_irq0_enabled(dma[i], true);
  }
  irq_set_exclusive_handler(DMA_IRQ_0, on_dma);
  irq_set_enabled(DMA_IRQ_0, true);
  dma_channel_start(dma[0]);
  pio_sm_set_enabled(pio, sm, true);
}

static void setup_keys(void) {
  static const float hz[KEYS] = { 261.63f, 293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 493.88f, 523.25f };
  for (int i = 0; i < 1024; i++) {
    float t = 2 * (float)M_PI * i / 1024;
    wave[i] = (int16_t)(PEAK * (0.75f * sinf(t) + 0.25f * sinf(2 * t)));
  }
  for (int k = 0; k < KEYS; k++) {
    key[k].step = (uint32_t)(hz[k] * 4294967296.0f / RATE);
    gpio_init(PIN_KEY + k);
    gpio_pull_up(PIN_KEY + k);                  // ボタンは GND との間につなぐ
    gpio_set_inover(PIN_KEY + k, GPIO_OVERRIDE_INVERT);   // 押すと 1 に見える
  }
}

int main(void) {
  setup_keys();
  setup_i2s();
  while (true) tight_loop_contents();           // 音は割り込みと DMA と PIO が続ける
}
