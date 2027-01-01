# PIO で LCD を動かす

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/lcd/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードから 12 本の線が LCD へつながり、LCD の中で色とりどりのボールが跳ねている" width="420">

LCD は、8 本の線をいっぺんに使うと、ぐっと速くなります。PIO が 1 バイトを約 67 ナノ秒（ns）で送り、320 × 240 の絵を約 10 ミリ秒で書き換えます。

PIO のプログラムは 3 命令。DMA が画素を運ぶので、CPU はその間に次の絵を描けます。

絵はイメージです。電源と GND の配線は省いています。

## 1 本で送るか、8 本で送るか

同じ LCD に、320 × 240 の同じ絵を送ります。左は SPI で 1 ビットずつ、右は 8 ビットずつです。ホームページ版では、書き換えが進む様子を、実際の速さで見られます。

<img src="img/2_race.webp" alt="SPI の速さ、SPI、SPI で書き換える LCD、8 ビット並列（PIO）、8 ビット並列で書き換える LCD" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/lcd/#race)

規格は、LCD の制御 IC（ILI9488）のデータシートの値です。40 MHz では、動いても保証はありません。この IC の SPI は 16 ビットの色を受け取れないので、1 ピクセルに 3 バイト使います。8 ビット並列なら 2 バイトで済みます。

## 変わった所だけ送る

LCD は、送られた絵を自分で覚えています。だから、動いた所だけを送れば足ります。桃色の枠が、今送っている範囲です。

<img src="img/3_part.webp" alt="送り方、送っている範囲を枠で示した LCD の画面" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/lcd/#part)

## 読む瞬間に、データを動かさない

LCD は、WR が 0 から 1 に上がる瞬間にデータを読みます。その前後 10 ns は、データを変えてはいけません。ホームページ版では、色を選ぶと、送る 2 バイトが変わります。

<img src="img/4_wave.webp" alt="色、プログラム、WR とデータの波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/lcd/#wave)

## LCD への頼み方は、3 つの命令

8 本の線には、命令とデータの両方が通ります。DC の線が 0 なら命令、1 ならデータです。

- <b>1. 横の範囲を伝える</b> 命令 `0x2A` に続けて、左端と右端を 2 バイトずつ送ります。
- <b>2. 縦の範囲を伝える</b> 命令 `0x2B` に続けて、上端と下端を 2 バイトずつ送ります。
- <b>3. 色を流し込む</b> 命令 `0x2C` に続けて、1 ピクセル 2 バイトの色を送ります。場所は LCD が自動で進めます。

### VGA との違い

|  |  |  |
|---|---|---|
|  | <b>VGA のモニター</b> | <b>この LCD</b> |
| 絵を覚える所 | マイコンのメモリー | LCD の中のメモリー |
| 送る量 | 毎秒 約 60 回、全部を送り続ける | 変わったときに、変わった所だけでよい |
| 遅れたら | 画面が崩れる | 書き換えが遅くなるだけ |

## 配線

LCD は、3.5 インチ、480 × 320 の ER-TFT035IPS-6（制御 IC は ILI9488）です。D0〜D7 は、GP32〜39 に順番につなぎます。

<img src="img/5_wire.webp" alt="GP32〜39 を D0〜D7 へ、GP40 を WR、GP41 を DC、GP42 を CS、GP43 を RST へ。RD と電源は 3.3 V、バックライトは 5 V から 22 Ω を通す。GND は GND へ" width="760">

### 端子の名前は、製品で違います

DC は RS や C/D とも書かれます。D0〜D7 を DB8〜DB15 などと書く製品もあります。説明書で「8 ビットのときに使う 8 本」を確かめてください。

### 8 ビットへの切り替え

IM0〜IM2 という端子で、つなぎ方を選びます。この LCD では、IM0 と IM1 を 3.3 V、IM2 を GND につなぐと 8 ビットになります。

### バックライト

5 V から 22 Ω（0.5 W）を通して、約 90 mA を流します。明るさは変えず、つけたままにします。

## プログラム

ボールを 40 個跳ねさせます。絵の大きさは 320 × 240 で、画面の真ん中に出します。480 × 320 の画面全体では、2 枚分が 614 KB になり、520 KB のメモリーに収まらないからです。絵 2 枚分のメモリーを使い、片方を送る間に、もう片方へ次の絵を描きます。

### [lcd.pio](lcd.pio)

```asm
; 8 ビット並列の LCD へ書き込む。1 バイト = 10 サイクル = 66.7 ns

.program lcd_write
.side_set 1
.wrap_target
    out pins, 8     side 1          ; 8 本にデータを出す。無ければ、WR = 1 のまま待つ
    nop             side 0  [4]     ; WR を下げる
    nop             side 1  [3]     ; WR を上げる瞬間に、LCD がデータを読む
.wrap
```

### [main.c](main.c)

```c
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
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(lcd C CXX ASM)
pico_sdk_init()

add_executable(lcd main.c)
pico_generate_pio_header(lcd ${CMAKE_CURRENT_LIST_DIR}/lcd.pio)
target_link_libraries(lcd pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(lcd)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/lcd -B build/lcd -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/lcd
```

`build/lcd/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、LCD の模型に正しい命令と画素が届くこと、信号の時間がデータシートに合うことを確かめています。</b> 本物の LCD での映りは、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>信号は 3.3 V です。</b> 電源の電圧は製品で違います。5 V で使う製品でも、信号の線に 5 V が出ないことを確かめてください。
- <b>色や向きが違うとき。</b> 赤と青が逆なら命令 `0x36` の値を `0x20` に、明暗が逆なら命令 `0x21` を `0x20` にします。
- <b>速さには、余裕があります。</b> 書き込みの間隔は 66.7 ns で、規格の最短は 30 ns です。線が短ければ、待つサイクルを減らしてさらに速くできます。線が長くて乱れるときは、`sm_config_set_clkdiv` で遅くします。
- <b>絵の境目が、一瞬ずれて見えることがあります。</b> LCD が画面を描く時期と、書き換えの時期を合わせていないためです。TE 端子のある製品なら、合わせられます。
- <b>クロックを 150 MHz より上げるとき。</b> 書き込みも速くなります。間隔が 30 ns を、WR が 0 の時間と 1 の時間が 15 ns を下回らないようにします。

---

[サンプルの一覧へ戻る](../../README.md)
