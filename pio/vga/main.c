// VGA モニターで遊ぶブロック崩し。640×480、256 色、60 Hz
#include <math.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "i2s.pio.h"
#include "vga.pio.h"

#define PIN_LEFT   16       // ボタン。GND との間につなぐ
#define PIN_RIGHT  17
#define PIN_BCLK   28       // アンプ（なくてもよい）。GP29 が LRC、GP30 が DATA
#define PIN_DATA   30
#define PIN_RGB    32       // GP32〜33 が青、GP34〜36 が緑、GP37〜39 が赤
#define PIN_HSYNC  40
#define PIN_VSYNC  41
#define W 640
#define H 480

static uint8_t screen[H][W] __attribute__((aligned(4)));    // 1 ピクセル = 1 バイト
static uint8_t *const top = screen[0];

// ---- 画面を送り続ける。始めたあと、CPU は何もしなくてよい ----
static void setup_vga(PIO pio) {
  const uint hs = 0, vs = 1, rgb = 2;
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  for (int i = 0; i < 8; i++) pio_gpio_init(pio, PIN_RGB + i);
  pio_gpio_init(pio, PIN_HSYNC);
  pio_gpio_init(pio, PIN_VSYNC);

  uint off = pio_add_program(pio, &vga_hsync_program);
  pio_sm_config c = vga_hsync_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_HSYNC);
  sm_config_set_clkdiv_int_frac8(&c, 6, 0);     // 150 MHz ÷ 6 = 25 MHz
  pio_sm_set_consecutive_pindirs(pio, hs, PIN_HSYNC, 1, true);
  pio_sm_init(pio, hs, off, &c);

  off = pio_add_program(pio, &vga_vsync_program);
  c = vga_vsync_program_get_default_config(off);
  sm_config_set_set_pins(&c, PIN_VSYNC, 1);
  pio_sm_set_pins_with_mask64(pio, vs, 1ull << PIN_VSYNC, 1ull << PIN_VSYNC);
  pio_sm_set_consecutive_pindirs(pio, vs, PIN_VSYNC, 1, true);
  pio_sm_init(pio, vs, off, &c);
  pio_sm_put(pio, vs, H - 1);

  off = pio_add_program(pio, &vga_rgb_program);
  c = vga_rgb_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_RGB, 8);
  sm_config_set_out_shift(&c, true, true, 32);  // 左のピクセルから順に出す
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  pio_sm_set_consecutive_pindirs(pio, rgb, PIN_RGB, 8, true);
  pio_sm_init(pio, rgb, off, &c);
  pio_sm_put(pio, rgb, W - 1);

  // 1 つ目の DMA が 1 画面を送り、2 つ目が読む場所を先頭に戻して、また始める
  int send = dma_claim_unused_channel(true), again = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(send);
  channel_config_set_dreq(&d, pio_get_dreq(pio, rgb, true));
  channel_config_set_chain_to(&d, again);
  dma_channel_configure(send, &d, &pio->txf[rgb], screen, W * H / 4, false);
  d = dma_channel_get_default_config(again);
  channel_config_set_read_increment(&d, false);
  dma_channel_configure(again, &d, &dma_hw->ch[send].al3_read_addr_trig, &top, 1, true);

  pio_enable_sm_mask_in_sync(pio, 1u << hs | 1u << vs | 1u << rgb);
}

// ---- 効果音。I2S の回と同じアンプへ送る ----
#define BEEP 2400                               // 50 ミリ秒
static int16_t beep[3][BEEP];
static int beep_dma;

static void setup_sound(PIO pio) {
  static const float hz[3] = { 440, 880, 160 };  // 板、ブロック、落とした
  for (int n = 0; n < 3; n++)
    for (int i = 0; i < BEEP; i++)
      beep[n][i] = (int16_t)(5000 * sinf(2 * (float)M_PI * hz[n] * i / 48000) * (BEEP - i) / BEEP);
  pio_set_gpio_base(pio, 16);
  uint off = pio_add_program(pio, &i2s_out_program);
  pio_sm_config c = i2s_out_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DATA, 1);
  sm_config_set_sideset_pins(&c, PIN_BCLK);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (48000 * 32 * 2));
  for (uint p = PIN_BCLK; p <= PIN_DATA; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, 0, PIN_BCLK, 3, true);
  pio_sm_init(pio, 0, off + i2s_out_offset_start, &c);
  pio_sm_set_enabled(pio, 0, true);
  beep_dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(beep_dma);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_16);   // 同じ音が左右の両方に入る
  channel_config_set_dreq(&d, pio_get_dreq(pio, 0, true));
  dma_channel_configure(beep_dma, &d, &pio->txf[0], beep[0], 0, false);
}

static void play(int n) {
  if (dma_channel_is_busy(beep_dma)) return;
  dma_channel_transfer_from_buffer_now(beep_dma, beep[n], BEEP);
}

// ---- ゲーム ----
#define COLS 10
#define ROWS 6
#define BALL 12
#define PAD_W 96
#define PAD_Y 440
static const uint8_t color[ROWS] = { 0xe0, 0xf0, 0xfc, 0x1c, 0x1b, 0x83 };   // 赤 橙 黄 緑 水色 紫
static bool block[ROWS][COLS];
static int left, balls, pad, x, y, dx, dy;

static void box(int bx, int by, int w, int h, uint8_t c) {
  for (int i = 0; i < h; i++) memset(&screen[by + i][bx], c, w);
}

static void draw_block(int r, int c) {
  box(c * 64 + 2, 48 + r * 24, 60, 20, block[r][c] ? color[r] : 0);
}

static void new_ball(void) {
  x = pad + PAD_W / 2; y = 300; dx = 2; dy = 6;
}

static void new_game(void) {
  memset(screen, 0, sizeof screen);
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) {
      block[r][c] = true;
      draw_block(r, c);
    }
  left = ROWS * COLS; balls = 3; pad = (W - PAD_W) / 2;
  for (int i = 0; i < balls; i++) box(8 + i * 20, 12, 12, 12, 0xff);
  new_ball();
}

// 1 画面に 1 回。動く物を消し、動かし、描き直す
static void step(bool go_left, bool go_right) {
  box(x, y, BALL, BALL, 0);
  for (int i = 0; i < 4; i++) {                 // ボールの四隅にあったブロックを描き直す
    int r = (y + (i & 1) * (BALL - 1) - 48) / 24, c = (x + (i >> 1) * (BALL - 1)) / 64;
    if (r >= 0 && r < ROWS) draw_block(r, c);
  }
  box(pad, PAD_Y, PAD_W, 12, 0);
  if (go_left && pad >= 6) pad -= 6;
  if (go_right && pad <= W - PAD_W - 6) pad += 6;
  x += dx; y += dy;
  if (x < 0) { x = 0; dx = -dx; }
  if (x > W - BALL) { x = W - BALL; dx = -dx; }
  if (y < 28) { y = 28; dy = -dy; }

  int r = (y + BALL / 2 - 48) / 24, c = (x + BALL / 2) / 64;   // ボールの中心にあるブロック
  if (y + BALL / 2 >= 48 && r < ROWS && block[r][c]) {
    block[r][c] = false;
    draw_block(r, c);
    dy = -dy; left--; play(1);
  }
  if (dy > 0 && y + BALL >= PAD_Y && y < PAD_Y && x + BALL > pad && x < pad + PAD_W) {
    dx = (x + BALL / 2 - pad - PAD_W / 2) / 8;    // 当たった場所で、跳ね返る向きが変わる
    dy = -dy; y = PAD_Y - BALL; play(0);
  }
  if (y > H - BALL) {                           // 落とした
    play(2);
    box(8 + --balls * 20, 12, 12, 12, 0);
    new_ball();
  }
  if (balls == 0 || left == 0) new_game();
  box(pad, PAD_Y, PAD_W, 12, 0xff);
  box(x, y, BALL, BALL, 0xff);
}

static void setup_all(void) {
  gpio_init(PIN_LEFT);  gpio_pull_up(PIN_LEFT);
  gpio_init(PIN_RIGHT); gpio_pull_up(PIN_RIGHT);
  new_game();
  setup_vga(pio0);
  setup_sound(pio1);
}

int main(void) {
  setup_all();
  while (true) {
    while (!gpio_get(PIN_VSYNC)) tight_loop_contents();
    while (gpio_get(PIN_VSYNC)) tight_loop_contents();      // 絵を送っていない時間に入った
    step(!gpio_get(PIN_LEFT), !gpio_get(PIN_RIGHT));
  }
}
