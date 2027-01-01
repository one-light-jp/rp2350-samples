// 2 つのコアで、1 枚の絵（マンデルブロ集合）を分けて計算し、LCD に出す
// ボタンを押すたびに、分け方が変わる。計算している間、コア 0 は GP6、コア 1 は GP7 の LED をつける
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/structs/sio.h"

#define PIN_BUSY0  6        // コア 0 が計算中の LED。コア 1 は次の GP7
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define PIN_DATA   32       // ここから下は 3.5 インチの LCD（ILI9488、480 × 320）。GP32〜39 が D0〜D7
#define PIN_WR     40
#define PIN_DC     41
#define PIN_CS     42
#define PIN_RST    43
#define HI(pin)    (1u << ((pin) - 32))     // GP32 から上は、別のレジスターで動かす

#define SIZE  240           // 絵の幅と高さ
#define LIMIT 256           // 1 つの点で、くり返す回数の上限
#define SPAN  0.6f          // 絵に入れる範囲の幅
#define LEFT  (-0.1f - SPAN / 2)
#define TOP   (0.85f + SPAN / 2)

enum { ONE, HALF, TAKE, WAYS };
static const char *const name[WAYS] = { "1 コアだけ", "上下に半分ずつ", "1 行ずつ取り合う" };

static uint16_t picture[SIZE][SIZE];        // 絵。2 つのコアは、いつも別々の行に書く
static uint16_t color[LIMIT + 1];           // くり返した回数を、色に変える表
static atomic_uint next_row;                // 次に計算する行。取り合うときに使う
static volatile uint32_t busy_us[2];        // コアごとの、計算していた時間

// 1 行ぶんの計算。点によって、くり返す回数が大きく違う
static void draw_row(uint row) {
  float b = TOP - row * (SPAN / SIZE);
  for (uint i = 0; i < SIZE; i++) {
    float a = LEFT + i * (SPAN / SIZE), x = 0, y = 0;
    uint n = 0;
    while (n < LIMIT) {
      float xx = x * x, yy = y * y;
      if (xx + yy > 4) break;
      y = 2 * x * y + b;
      x = xx - yy + a;
      n++;
    }
    picture[row][i] = color[n];
  }
}

// 自分の分を計算する。両方のコアが、これを同時に動かす
static void work(uint way) {
  uint core = get_core_num();
  uint32_t t = time_us_32();
  gpio_put(PIN_BUSY0 + core, 1);
  if (way == TAKE) {
    uint row;                               // 番号を 1 つ取り、次の番号に進める
    while ((row = atomic_fetch_add(&next_row, 1)) < SIZE) draw_row(row);
  } else {
    uint from = 0, to = SIZE;
    if (way == HALF) { from = core * SIZE / 2; to = from + SIZE / 2; }
    if (way == ONE && core == 1) to = 0;    // コア 1 は休み
    for (uint row = from; row < to; row++) draw_row(row);
  }
  gpio_put(PIN_BUSY0 + core, 0);
  busy_us[core] = time_us_32() - t;
}

// コア 1 の仕事: 合図が来たら計算し、終わったら知らせる
static void core1_main(void) {
  while (true) {
    uint32_t way = multicore_fifo_pop_blocking();
    work(way);
    multicore_fifo_push_blocking(way);
  }
}

// 1 バイトを 8 本の線に出す。WR を 0 から 1 に上げた瞬間に、LCD が読む
static inline void put8(uint8_t v) {
  sio_hw->gpio_hi_clr = 0xff | HI(PIN_WR);
  sio_hw->gpio_hi_set = v;
  busy_wait_at_least_cycles(5);
  sio_hw->gpio_hi_set = HI(PIN_WR);
  busy_wait_at_least_cycles(5);
}

static void lcd_command(uint8_t command, const uint8_t *data, size_t length) {
  gpio_put(PIN_DC, 0);                      // 0 = 命令
  put8(command);
  gpio_put(PIN_DC, 1);                      // 1 = データ
  while (length--) put8(*data++);
}

// これから書く範囲を決める。続けて送った色が、左上から順に入る
static void lcd_window(uint x, uint y, uint w, uint h) {
  uint x1 = x + w - 1, y1 = y + h - 1;
  lcd_command(0x2a, (uint8_t[]){ x >> 8, x, x1 >> 8, x1 }, 4);
  lcd_command(0x2b, (uint8_t[]){ y >> 8, y, y1 >> 8, y1 }, 4);
  lcd_command(0x2c, NULL, 0);
}

static void lcd_init(void) {
  for (uint p = PIN_DATA; p <= PIN_RST; p++) {
    gpio_init(p);
    gpio_put(p, p >= PIN_WR);               // WR、DC、CS、RST は 1 から始める
    gpio_set_dir(p, GPIO_OUT);
  }
  gpio_put(PIN_RST, 0);
  sleep_ms(10);
  gpio_put(PIN_RST, 1);                     // リセットを外す
  sleep_ms(120);
  gpio_put(PIN_CS, 0);                      // 話す相手は LCD だけなので、選んだままにする
  lcd_command(0x11, NULL, 0);               // 眠りから起こす
  sleep_ms(120);
  lcd_command(0x3a, (uint8_t[]){ 0x55 }, 1);            // 1 つの点は 16 ビット
  lcd_command(0x36, (uint8_t[]){ 0x28 }, 1);            // 横長に使う
  lcd_command(0x21, NULL, 0);               // IPS の LCD なので、色を反転する
  lcd_window(0, 0, 480, 320);               // 画面全体を黒くしてから、
  for (uint i = 0; i < 480 * 320 * 2; i++) put8(0);
  lcd_command(0x29, NULL, 0);               // 表示を始める
}

// 絵を画面の真ん中に出す。送り終わるまで、CPU は手を離せない
static void lcd_show(void) {
  lcd_window((480 - SIZE) / 2, (320 - SIZE) / 2, SIZE, SIZE);
  for (uint y = 0; y < SIZE; y++)
    for (uint x = 0; x < SIZE; x++) {
      put8(picture[y][x] >> 8);
      put8(picture[y][x]);
    }
}

static void run(uint way) {
  next_row = 0;
  uint32_t t = time_us_32();
  multicore_fifo_push_blocking(way);        // コア 1 に合図を送り、
  work(way);                                // 自分も同時に計算する
  multicore_fifo_pop_blocking();            // コア 1 が終わるのを待つ
  t = time_us_32() - t;
  lcd_show();
  printf("%s: %lu ミリ秒（コア 0 は %lu、コア 1 は %lu）\n", name[way], (unsigned long)t / 1000,
         (unsigned long)busy_us[0] / 1000, (unsigned long)busy_us[1] / 1000);
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(3u << PIN_BUSY0);
  gpio_set_dir_out_masked(3u << PIN_BUSY0);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  for (uint n = 0; n < LIMIT; n++) {        // 青から白、だいだいへ。上限まで行った点は黒
    uint r = 15.5f + 15.5f * sinf(0.16f * n + 4.2f);
    uint g = 31.5f + 31.5f * sinf(0.16f * n + 5.0f);
    uint b = 15.5f + 15.5f * sinf(0.16f * n + 5.9f);
    color[n] = r << 11 | g << 5 | b;
  }
  lcd_init();
  multicore_launch_core1(core1_main);

  for (uint way = ONE;; way = (way + 1) % WAYS) {
    memset(picture, 0, sizeof picture);     // 前の絵を消してから始める
    run(way);
    while (gpio_get(PIN_BUTTON)) tight_loop_contents();     // 押されるまで待つ
    sleep_ms(20);
    while (!gpio_get(PIN_BUTTON)) tight_loop_contents();    // 離されるまで待つ
    sleep_ms(20);
  }
}
