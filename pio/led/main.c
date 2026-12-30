// カラー LED (WS2812B) 8 個に、虹を流す。ボタンで模様が変わる
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"

#define PIN_LED    44       // 5 V への変換を通して、1 個目の DIN へ
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define LEDS       8
#define BRIGHT     40       // 明るさの上限 (0〜255)。上げると電流も増える

static uint32_t frame[LEDS];        // 1 個につき 1 語。上から 緑、赤、青
static int dma;

static uint32_t color(int r, int g, int b) {
  return (uint32_t)(g * BRIGHT / 255) << 24 | (r * BRIGHT / 255) << 16 | (b * BRIGHT / 255) << 8;
}

// 色の輪。h は 0〜767 で、赤 → 緑 → 青 → 赤
static uint32_t wheel(int h) {
  h %= 768;
  int up = h % 256, down = 255 - up;
  if (h < 256) return color(down, up, 0);
  if (h < 512) return color(0, down, up);
  return color(up, 0, down);
}

static void draw(int mode, uint32_t t) {
  for (int i = 0; i < LEDS; i++) {
    int level = t % 200 < 100 ? t % 100 : 99 - t % 100;       // 0 → 99 → 0
    if (mode == 0) frame[i] = wheel(t * 4 + i * 768 / LEDS);                // 虹が流れる
    if (mode == 1) frame[i] = i == (int)(t / 8 % LEDS) ? wheel(t) : 0;      // 1 個ずつ走る
    if (mode == 2) frame[i] = color(level * 2, level, level / 4);           // ゆっくり明滅
  }
}

static void led_init(void) {
  PIO pio = pio0;
  uint sm = pio_claim_unused_sm(pio, true);
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &ws2812_program);
  pio_sm_config c = ws2812_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_LED);
  sm_config_set_out_shift(&c, false, true, 24); // 上のビットから 24 個送ったら、次の語へ
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 10e6f);    // 1 命令 = 100 ナノ秒
  pio_gpio_init(pio, PIN_LED);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_LED, 1, true);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);

  dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma, &d, &pio->txf[sm], NULL, 0, false);
}

int main(void) {
  int mode = 0;
  bool was = false;
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  led_init();
  for (uint32_t t = 0;; t++) {
    bool now = !gpio_get(PIN_BUTTON);
    if (now && !was) mode = (mode + 1) % 3;
    was = now;
    draw(mode, t);
    dma_channel_transfer_from_buffer_now(dma, frame, LEDS);   // 送るのは DMA と PIO。0.25 ミリ秒で終わる
    sleep_ms(20);                               // 次まで線が 0 のまま。これが「表示して」の合図になる
  }
}
