# 時間に厳しい仕事をまかせる

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

2 コア特集の 5 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/dedicated/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードのコア 1 がモーターを回し、コア 0 が LCD に絵を描いている絵。左にモーターとその基板、LED 2 個、ボタン、右に小さな LCD がつながる" width="420">

モーターを 2 ミリ秒ごとに 1 歩ずつ回しながら、画面に絵を描き続けます。絵を 1 枚送るのに約 25 ミリ秒。その間、コアは動けません。

そこで、片方のコアをモーターの専任にします。絵がどれだけ重くても、モーターは時間どおりに回ります。

絵はイメージです。抵抗と、電源と GND の配線は省いています。

## 絵の合間に回すと、間隔がずれる

図は、コア 0 が絵の合間にモーターを回す様子です。左は、サンプルが LCD に出す画面です。針はモーターの向き、下の棒は 1 歩ごとの間隔です。緑は時間どおり、赤はずれた歩です。

<img src="img/2_try.webp" alt="モーターの係、LCD の画面。モーターの向きを示す針と、1 歩ごとの間隔の棒グラフ、60 ミリ秒の間に起きること、コア 0 とコア 1 の仕事を、時間の順に並べた図" width="760">

## 時間を守る、3 つのこつ

コアを 1 つ専任にしても、書き方しだいで間隔は揺れます。サンプルでは、次の 3 つを守っています。

- <b>前の予定から数える</b> 「今から 2 ミリ秒後」と数えると、少しの遅れが積もります。`next += PERIOD` なら、次の 1 歩で元に戻ります。
- <b>RAM に置いて動かす</b> プログラムは、ふつうフラッシュから読みます。もう片方のコアと取り合いになると、待たされます。`__not_in_flash_func` で RAM に置けば、待ちません。
- <b>時計と仕事だけにする</b> コア 1 は、`printf()` も画面も触りません。歩いた数を変数に書くだけで、見せるのはコア 0 の仕事です。

## コアを 1 つ使うのは、どんなとき？

時間を守る方法は、ほかにもあります。軽い順に考えて、足りなければ次へ進みます。

|  | 時間の守り方 | 向く仕事 |
|---|---|---|
| ほかの仕事の合間に | ほかの仕事が終わるまで遅れる | ボタンを見る、LED を点滅させる |
| タイマー割り込み | だいたい守る。別の割り込みや、鍵をかけている間は遅れる | すぐ終わる仕事を、ときどき |
| PIO | 1 クロックの単位で守る | 決まった形の信号を出す。[PIO でモーターを回す](../../pio/stepper/README.md)回が、この方法です |
| コア 1 を専任に | 1 マイクロ秒ほどの単位で守る | センサーを読み、計算し、次の動きを決める。これを休まずくり返す |

<b>決まった間隔で回すだけなら、PIO でも足ります。</b> コアを専任にする良さは、1 歩ごとに C で考えられることです。重さに合わせて速さを変える、倒れないように釣り合いを取る、といった仕事に向いています。

## 配線

LED、ボタン、LCD は、[前の回](../split/README.md)と同じです。そこに、28BYJ-48 と ULN2003 の基板を追加します。

<img src="img/3_wire.webp" alt="GP2〜5 は ULN2003 の基板の IN1〜IN4 へ。基板の電源は外部の 5 V。GP6 と GP7 は、1 kΩ と LED を通って GND へ。ボタンは GP16 と GND の間。LCD は GP36〜41、3V3、GND につなぐ" width="760">

### 5 V は、別に用意する

コイルは、2 組なら約 0.2 A 流します。ボードの 3.3 V からは取らず、5 V の電源を ULN2003 の基板につなぎます。GND は、ボードと必ずつないでください。

### マイコンのピンに、直接つながない

コイルの電流は、ピンが流せる量を超えます。必ず ULN2003 の基板を通します。

## プログラム

電源を入れると、コア 0 が絵の合間に回します。モーターはほとんど進まず、「遅れ」の LED がつくはずです。ボタンを押すとコア 1 の専任に変わり、約 0.5 秒で棒が緑にそろって、「時間どおり」の LED がつきます。もう一度押すと戻ります。

### [main.c](main.c)

```c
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
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(motor C CXX ASM)
pico_sdk_init()

add_executable(motor main.c)
target_link_libraries(motor pico_stdlib pico_multicore hardware_spi)
pico_enable_stdio_usb(motor 1)
pico_add_extra_outputs(motor)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/dedicated -B build/dedicated -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/dedicated
```

`build/dedicated/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムの 2 つのコアを、PC 上の模擬実行で動かし、確かめています。</b> コア 0 が合間に回すと間隔は約 25 ミリ秒、コア 1 の専任では、すべての歩がちょうど 2000 マイクロ秒でした。係を切り替えるときも、コイルの順番は乱れませんでした。模擬実行には、メモリの取り合いによる遅れが入っていません。実機での間隔は、試作品で測ってからお知らせします。

## 使う前に知っておきたいこと

- <b>止める合図のあとは、返事を待ちます。</b> 待たずにコア 0 が引き取ると、2 つのコアが同時に 1 歩進め、コイルの順番が崩れることがあります。
- <b>フラッシュに書き込む間は、コア 1 も止まります。</b> 設定の保存などで書くときは、先にモーターを止めてください。[次の回](../limits/README.md)で、くわしく紹介します。
- <b>DMA でも、助けになります。</b> 絵を DMA で送れば、送っている間のコア 0 は空きます。それでも、絵を計算している間は待たせるので、間隔はそろいません。
- <b>速くするなら、加速が要ります。</b> この例は、1 秒に 500 歩です。28BYJ-48 が止まった状態から動き出せるのは、何も付けないときで 600 歩までです。それより速くするときは、少しずつ間隔を縮めます。
- <b>回し続けると、モーターは熱くなります。</b> この例は、電源を切るまで回り続けます。長く動かすときは、熱さを確かめてください。

---

[サンプルの一覧へ戻る](../../README.md)
