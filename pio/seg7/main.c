// 7 セグ 4 桁のタイマー。光らせ続けるのは PIO と DMA で、CPU は表を書き換えるだけ
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "seg7.pio.h"

#define PIN_BRIGHT 16       // ボタン。GND との間につなぐ。押すたびに明るさが変わる
#define PIN_STOP   17       // ボタン。押している間、CPU を止める
#define PIN_DIGIT  24       // GP24〜27 が桁 (左から)。トランジスタへ
#define PIN_SEG    32       // GP32〜39 が a、b、c、d、e、f、g、点
#define SLOT       2000     // 1 桁の持ち時間 (マイクロ秒)。4 桁で 8 ミリ秒 = 1 秒に 125 周

// 1 桁につき 2 語: 光らせる、消す。DMA がくり返し読むので、32 バイトの境目に置く
static volatile uint32_t table[4][2] __attribute__((aligned(32)));

static const uint8_t shape[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };

// digit 番目の桁を、seg の形で光らせる。bright は 1〜95 (%)
static void show(int digit, uint8_t seg, int bright) {
  uint32_t on = SLOT * bright / 100;            // 命令 3 つ分の 3 マイクロ秒を引いて渡す
  table[digit][0] = (on - 3) << 16 | seg << 8 | 1u << digit;
  table[digit][1] = (SLOT - on - 3) << 16;
}

static void show_time(uint32_t tenths, int bright) {
  uint32_t v = tenths % 10000;
  for (int d = 3; d >= 0; d--, v /= 10) {
    uint8_t seg = shape[v % 10];
    if (d == 2) seg |= 0x80;                    // 小数点
    if (d < 2 && v == 0) seg = 0;               // 左の余分な 0 は消す
    show(d, seg, bright);
  }
}

static void seg7_init(void) {
  PIO pio = pio0;
  uint sm = pio_claim_unused_sm(pio, true);
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &seg7_program);
  pio_sm_config c = seg7_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DIGIT, 16);    // GP24〜39。間の GP28〜31 は PIO につながないので動かない
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 1e6f);     // 1 命令 = 1 マイクロ秒
  for (uint i = 0; i < 4; i++) pio_gpio_init(pio, PIN_DIGIT + i);
  for (uint i = 0; i < 8; i++) pio_gpio_init(pio, PIN_SEG + i);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_DIGIT, 4, true);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_SEG, 8, true);
  pio_sm_init(pio, sm, off, &c);

  int dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  channel_config_set_ring(&d, false, 5);        // 32 バイト読んだら、表の先頭に戻る
  dma_channel_configure(dma, &d, &pio->txf[sm], table, dma_encode_endless_transfer_count(), true);
  pio_sm_set_enabled(pio, sm, true);
}

int main(void) {
  static const uint8_t level[] = { 50, 95, 5, 20 };
  int bright = 0;
  bool was = false;
  for (uint p = PIN_BRIGHT; p <= PIN_STOP; p++) {
    gpio_init(p);
    gpio_pull_up(p);
  }
  show_time(0, level[bright]);
  seg7_init();

  while (true) {
    show_time(time_us_64() / 100000, level[bright]);
    bool now = !gpio_get(PIN_BRIGHT);
    if (now && !was) bright = (bright + 1) % count_of(level);
    was = now;
    while (!gpio_get(PIN_STOP)) tight_loop_contents();        // CPU はここで足踏み。それでも消えない
    sleep_ms(20);
  }
}
