// 3.5 インチの LCD (ILI9488、480×320) の真ん中に、跳ねるボールを 40 個描く。1 秒に 60 枚
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "lcd.pio.h"

#define PIN_DATA  32        // GP32〜39 が D0〜D7
#define PIN_WR    40
#define PIN_DC    41        // 0 = 命令、1 = データ
#define PIN_CS    42
#define PIN_RST   43
#define LCD_W 480
#define LCD_H 320
#define W 320               // 絵の大きさ。2 枚分のメモリーに収まるように、画面より小さくする
#define H 240

static uint16_t screen[2][H][W];                // 片方を送る間に、もう片方へ描く
static PIO pio = pio0;
static const uint sm = 0;
static int dma;

// ---- LCD へ送る ----
// 全部のバイトを LCD が受け取るまで待つ
static void lcd_wait(void) {
  dma_channel_wait_for_finish_blocking(dma);
  pio->fdebug = 1u << (PIO_FDEBUG_TXSTALL_LSB + sm);
  while (!(pio->fdebug & 1u << (PIO_FDEBUG_TXSTALL_LSB + sm))) tight_loop_contents();
}

static void lcd_command(uint8_t cmd, const uint8_t *data, int n) {
  lcd_wait();
  gpio_put(PIN_DC, 0);
  pio_sm_put_blocking(pio, sm, cmd);
  lcd_wait();
  gpio_put(PIN_DC, 1);
  while (n--) pio_sm_put_blocking(pio, sm, *data++);
}

// (x, y) から w×h の範囲だけを書き換える。送り終わるのを待たずに戻る
static void lcd_draw(int x, int y, int w, int h, const void *pixels) {
  int x1 = x + w - 1, y1 = y + h - 1;
  lcd_command(0x2a, (uint8_t[]){ x >> 8, x, x1 >> 8, x1 }, 4);
  lcd_command(0x2b, (uint8_t[]){ y >> 8, y, y1 >> 8, y1 }, 4);
  lcd_command(0x2c, NULL, 0);
  dma_channel_transfer_from_buffer_now(dma, pixels, w * h * 2);
}

static void lcd_init(void) {
  for (uint p = PIN_DC; p <= PIN_RST; p++) {
    gpio_init(p);
    gpio_put(p, 1);
    gpio_set_dir(p, GPIO_OUT);
  }
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &lcd_write_program);
  pio_sm_config c = lcd_write_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DATA, 8);
  sm_config_set_sideset_pins(&c, PIN_WR);
  sm_config_set_out_shift(&c, true, true, 8);   // 1 バイト出すたびに、次をもらう
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  pio_sm_set_pins_with_mask64(pio, sm, 1ull << PIN_WR, 1ull << PIN_WR);
  for (uint p = PIN_DATA; p <= PIN_WR; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_DATA, 9, true);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);

  dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_8);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma, &d, &pio->txf[sm], NULL, 0, false);

  gpio_put(PIN_RST, 0);
  sleep_ms(10);
  gpio_put(PIN_RST, 1);
  sleep_ms(120);
  gpio_put(PIN_CS, 0);                          // つなぐのは LCD だけなので、選んだままにする
  lcd_command(0x11, NULL, 0);                   // 眠りから起こす
  lcd_wait();
  sleep_ms(120);
  lcd_command(0x3a, (uint8_t[]){ 0x55 }, 1);    // 1 ピクセル = 16 ビット
  lcd_command(0x36, (uint8_t[]){ 0x28 }, 1);    // 横長に使う
  lcd_command(0x21, NULL, 0);                   // IPS の LCD なので、色を反転する
}

// ---- 跳ねるボール。位置と速さは 1/16 ピクセル単位 ----
#define BALLS 40
static struct { int x, y, dx, dy, up, r; uint16_t color; } ball[BALLS];

static int pick(int n) {                        // 0〜n-1 のでたらめな数
  static uint32_t seed = 1;
  seed = seed * 1103515245 + 12345;
  return (seed >> 16) % n;
}

static void new_balls(void) {
  static const uint16_t color[6] = { 0xf96b, 0xfd20, 0xffe0, 0x4fe9, 0x3dff, 0xc41f };
  for (int i = 0; i < BALLS; i++) {
    int r = 5 + pick(10);
    ball[i].r = r;
    ball[i].x = (r + pick(W - 2 * r)) * 16;
    ball[i].y = (r + pick(120)) * 16;
    ball[i].dx = pick(65) - 32;
    ball[i].dy = 0;
    ball[i].up = 60 + pick(50);
    ball[i].color = __builtin_bswap16(color[i % 6]);    // LCD は上のバイトから受け取る
  }
}

static void move_balls(void) {
  for (int i = 0; i < BALLS; i++) {
    int r = ball[i].r * 16;
    ball[i].dy += 2;                            // 重力
    ball[i].x += ball[i].dx;
    ball[i].y += ball[i].dy;
    if (ball[i].x < r) { ball[i].x = r; ball[i].dx = -ball[i].dx; }
    if (ball[i].x > W * 16 - 16 - r) { ball[i].x = W * 16 - 16 - r; ball[i].dx = -ball[i].dx; }
    if (ball[i].y < r) { ball[i].y = r; ball[i].dy = 0; }
    if (ball[i].y > H * 16 - 16 - r) { ball[i].y = H * 16 - 16 - r; ball[i].dy = -ball[i].up; }
  }
}

static void draw_balls(uint16_t (*s)[W]) {
  memset(s, 0, sizeof screen[0]);
  for (int i = 0; i < BALLS; i++) {
    int x = ball[i].x >> 4, y = ball[i].y >> 4, r = ball[i].r;
    for (int j = -r; j <= r; j++) {
      int w = r;
      while (w * w + j * j > r * r) w--;
      for (int k = -w; k <= w; k++) s[y + j][x + k] = ball[i].color;
    }
  }
}

int main(void) {
  lcd_init();
  new_balls();
  for (int y = 0; y < LCD_H; y += LCD_H / 2) lcd_draw(0, y, LCD_W, LCD_H / 2, screen[0]);   // 真っ黒にしてから、表示を始める
  lcd_command(0x29, NULL, 0);
  absolute_time_t next = get_absolute_time();
  for (int back = 1;; back ^= 1) {
    move_balls();
    draw_balls(screen[back]);
    next = delayed_by_us(next, 16667);
    sleep_until(next);
    lcd_draw((LCD_W - W) / 2, (LCD_H - H) / 2, W, H, screen[back]);
  }
}
