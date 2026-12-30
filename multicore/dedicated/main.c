// モーターを 2 ミリ秒に 1 歩ずつ回しながら、LCD に絵を描き続ける
// ボタンを押すたびに、モーターの係が「コア 0 が絵の合間に」と「コア 1 だけで」に切り替わる
// 直前の 240 歩が時間どおりなら GP6、ずれていれば GP7 の LED をつける
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/spi.h"

#define PIN_COIL   2        // GP2〜5 を ULN2003 の IN1〜IN4 へ
#define PIN_OK     6        // 時間どおりのときの LED
#define PIN_LATE   7        // ずれているときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define PIN_BLK    36       // ここから下は LCD（ST7789、240 × 240）
#define PIN_CS     37
#define PIN_SCL    38
#define PIN_SDA    39
#define PIN_DC     40
#define PIN_RES    41

#define PERIOD 2000         // 1 歩の間隔。マイクロ秒
#define TURN   4096         // 1 回転の歩数
#define SIZE   240          // 画面の幅と高さ
#define GREEN  0x3ecf
#define RED    0xf9f1
#define GRAY   0x4a69

static uint16_t picture[SIZE][SIZE];

// モーターの係が書き、絵の係は読むだけ。書くのはいつも片方なので、鍵は要らない
static volatile uint32_t steps;             // 歩いた数
static volatile uint32_t gap[SIZE];         // 直前の 240 歩の間隔。マイクロ秒
static uint32_t last;                       // 前の 1 歩の時刻

// 電気を流すコイルの順番。この表と step() は、フラッシュを待たないように RAM に置く
static const uint8_t __not_in_flash("coil") coil[8] = { 1, 3, 2, 6, 4, 12, 8, 9 };

// 1 歩進める
static void __not_in_flash_func(step)(void) {
  uint32_t now = time_us_32(), n = steps;
  gpio_put_masked(15u << PIN_COIL, (uint32_t)coil[n % 8] << PIN_COIL);
  gap[n % SIZE] = now - last;
  last = now;
  steps = n + 1;
}

// コア 1 の仕事: 始めの合図から止める合図まで、時計だけを見て歩く
static void __not_in_flash_func(core1_main)(void) {
  while (true) {
    multicore_fifo_pop_blocking();          // 始めの合図を待つ
    uint32_t next = last + PERIOD;
    while (!multicore_fifo_rvalid()) {      // 止める合図が来るまで
      while ((int32_t)(time_us_32() - next) < 0) tight_loop_contents();
      step();
      next += PERIOD;                       // 「今から」ではなく「前の予定から」数える
    }
    multicore_fifo_pop_blocking();
    multicore_fifo_push_blocking(0);        // 止まったことを知らせる
  }
}

static void lcd_command(uint8_t command, const uint8_t *data, size_t length) {
  gpio_put(PIN_CS, 0);
  gpio_put(PIN_DC, 0);                      // 0 = 命令
  spi_write_blocking(spi0, &command, 1);
  gpio_put(PIN_DC, 1);                      // 1 = データ
  if (length) spi_write_blocking(spi0, data, length);
  gpio_put(PIN_CS, 1);
}

static void lcd_init(void) {
  spi_init(spi0, 40 * 1000 * 1000);         // 150 MHz を割るので、実際は 37.5 MHz
  gpio_set_function(PIN_SCL, GPIO_FUNC_SPI);
  gpio_set_function(PIN_SDA, GPIO_FUNC_SPI);
  const uint out[] = { PIN_CS, PIN_DC, PIN_RES, PIN_BLK };
  for (uint i = 0; i < count_of(out); i++) {
    gpio_init(out[i]);
    gpio_put(out[i], out[i] == PIN_CS);     // CS だけ 1 から始める
    gpio_set_dir(out[i], GPIO_OUT);
  }
  sleep_ms(10);
  gpio_put(PIN_RES, 1);                     // リセットを外す
  sleep_ms(120);
  lcd_command(0x11, NULL, 0);               // 眠りから起こす
  sleep_ms(120);
  lcd_command(0x3a, (uint8_t[]){ 0x55 }, 1);            // 1 つの点は 16 ビット
  lcd_command(0x36, (uint8_t[]){ 0x00 }, 1);            // 画面の向き
  lcd_command(0x21, NULL, 0);               // IPS の LCD なので、色を反転する
  lcd_command(0x2a, (uint8_t[]){ 0, 0, 0, SIZE - 1 }, 4);   // 横の範囲
  lcd_command(0x2b, (uint8_t[]){ 0, 0, 0, SIZE - 1 }, 4);   // 縦の範囲
  lcd_command(0x29, NULL, 0);               // 表示を始める
}

static void lcd_show(void) {
  lcd_command(0x2c, NULL, 0);               // これから絵を送る
  gpio_put(PIN_CS, 0);
  spi_set_format(spi0, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
  spi_write16_blocking(spi0, picture[0], SIZE * SIZE);
  spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
  gpio_put(PIN_CS, 1);
  gpio_put(PIN_BLK, 1);                     // 最初の絵が入ってから、明かりをつける
}

static void dot(int x, int y, int size, uint16_t color) {
  for (int j = 0; j < size; j++)
    for (int i = 0; i < size; i++) picture[y + j][x + i] = color;
}

// モーターの向きを示す針と、1 歩ごとの間隔のグラフを描く。ずれていなければ true
static bool draw(void) {
  uint32_t n = steps;
  bool ok = true;
  memset(picture, 0, sizeof picture);
  for (uint i = 0; i < 360; i++) {          // 文字盤
    float a = i * (float)M_PI / 180;
    dot(119 + 84 * sinf(a), 88 - 84 * cosf(a), i % 30 ? 2 : 5, GRAY);
  }
  float a = n % TURN * (2 * (float)M_PI / TURN);
  for (uint r = 0; r < 74; r++) dot(117 + r * sinf(a), 86 - r * cosf(a), 6, 0xffff);
  for (uint x = 0; x < SIZE; x++) {         // 棒 1 本が 1 歩。高さ 2 が 1 ミリ秒
    uint32_t us = gap[(n + x) % SIZE];
    bool late = us > PERIOD + 50 || us < PERIOD - 50;
    uint height = MIN(us / 500, 56u);
    for (uint y = 0; y < height; y++) picture[SIZE - 1 - y][x] = late ? RED : GREEN;
    if (late) ok = false;
  }
  return ok;
}

int main(void) {
  stdio_init_all();
  const uint32_t out = 15u << PIN_COIL | 1u << PIN_OK | 1u << PIN_LATE;
  gpio_init_mask(out);
  gpio_set_dir_out_masked(out);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  lcd_init();
  multicore_launch_core1(core1_main);

  bool helped = false, was = true;          // コア 1 にまかせているか、ボタンの前の状態
  last = time_us_32();
  for (uint frame = 1;; frame++) {
    bool ok = draw();
    lcd_show();                             // 送り終わるまで、コア 0 は動けない
    if (!helped && time_us_32() - last >= PERIOD) step();   // 絵の合間に 1 歩
    gpio_put(PIN_OK, ok);
    gpio_put(PIN_LATE, !ok);

    bool now = gpio_get(PIN_BUTTON);        // 絵 1 枚ごとに 1 回だけ見るので、バタつきは気にしない
    if (was && !now) {
      multicore_fifo_push_blocking(1);      // 始め、または止める合図
      if (helped) multicore_fifo_pop_blocking();    // 止まるまで待ってから、引き取る
      helped = !helped;
    }
    was = now;
    if (frame % 32 == 0) {
      uint32_t low = UINT32_MAX, high = 0;
      for (uint i = 0; i < SIZE; i++) {
        uint32_t us = gap[i];
        low = MIN(low, us);
        high = MAX(high, us);
      }
      printf("%s: 1 歩の間隔 %lu〜%lu マイクロ秒\n", helped ? "コア 1 だけで" : "コア 0 が絵の合間に",
             (unsigned long)low, (unsigned long)high);
    }
  }
}
