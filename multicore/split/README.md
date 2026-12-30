# 計算を半分ずつ

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

2 コア特集の 4 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/split/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの 2 つのコアが、1 枚の絵を分けて計算している絵。左に LED 2 個とボタン、右に小さな LCD がつながる" width="420">

この絵は、写真ではありません。5 万 7600 個の点の色を、1 つずつ計算して作る「マンデルブロ集合」です。

コアは 2 つ。上半分と下半分に分ければ、2 倍速くなりそうです。ところが、この絵では 1 割も速くなりません。分け方を変えて、2 倍に近づけます。

絵はイメージです。抵抗と、LCD の電源と GND の配線は省いています。

## 3 つの分け方で、同じ絵を描く

サンプルは、1 コアだけ、上下に半分ずつ、1 行ずつ取り合う、の 3 つを切り替えられます。図は「1 行ずつ取り合う」で描き終えた所です。絵の左の帯は、その行を計算したコアの色で、緑がコア 0、赤がコア 1 です。

<img src="img/2_try.webp" alt="マンデルブロ集合の絵と、分け方ごとの時間の表。1 コアだけが 100、上下に半分ずつが 92、1 行ずつ取り合うが 50" width="760">

## 「半分」は、広さではなく手間で考える

黒い点は、上限の 256 回まで計算をくり返します。青い点は、数回で終わります。同じ 120 行でも、黒の多い下半分に、手間のほとんどが集まっています。

- <b>細かく分けて、取り合う</b> 終わったコアが、次の 1 行を取りに行きます。手間がどこに偏っていても、2 つとも最後まで働きます。
- <b>番号は、アトミックに取る</b> 「次は何行目？」の数は、2 つのコアで使います。`atomic_fetch_add()` なら、同じ行を 2 つのコアが取ることはありません。
- <b>書く場所は、分けておく</b> 行が違えば、書くメモリも違います。だから、絵のほうには鍵が要りません。

## どれだけ速くなるか

サンプルと同じ絵での比較です。1 コアだけのときを 100 としました。

|  | どう分ける | 計算の量から | 実機 | 向く場面 |
|---|---|---|---|---|
| 1 コアだけ | コア 0 が全部 | 100 | これから測ります | もう片方に、別の仕事がある |
| 上下に半分ずつ | 120 行ずつ、先に決める | 92（1.08 倍） | これから測ります | どこも同じ手間の計算 |
| 1 行ずつ取り合う | 空いたコアが、次の行へ | 50（1.99 倍） | これから測ります | 場所によって手間が違う計算 |

<b>ちょうど 2 倍には、なりません。</b> 最後の 1 行を片方が計算している間、もう片方は待つからです。実機では、2 つのコアがメモリを取り合う分も遅くなります。どれだけ遅くなるかは、測ってからお知らせします。

## 配線

LED とボタンは、[1〜3 回目](../first/README.md)と同じです。そこに、240 × 240 の小さな LCD を追加します。例は、秋月電子通商の M154-240240-RGB（通販コード 131019）です。

<img src="img/3_wire.webp" alt="GP6 と GP7 から、それぞれ 1 kΩ と LED を通って GND へ。ボタンは GP16 と GND の間。LCD は GP36〜41、3V3、GND につなぐ。つなぎ先は下の表と同じ" width="760">

### LCD のつなぎ先

| LCD の端子 | ボードのピン | 役目 |
|---|---|---|
| 1 GND | GND（33 番） | 0 V |
| 2 VCC | 3V3（34 番） | 3.3 V |
| 3 SCL | GP38（49 番） | データの拍子 |
| 4 SDA | GP39（50 番） | 送るデータ |
| 5 RES | GP41（52 番） | 0 でリセット |
| 6 DC | GP40（51 番） | 0 = 命令、1 = データ |
| 7 CS | GP37（48 番） | 0 の間だけ、話を聞く |
| 8 BLK | GP36（47 番） | 0 で明かりを消す |

## プログラム

電源を入れると、1 コアだけで描きます。ボタンを押すたびに、上下に半分ずつ、1 行ずつ取り合う、と分け方が変わります。計算中のコアの LED がつくので、先に休んだほうが見てわかります。時間は、USB で PC に送ります。

### [main.c](main.c)

```c
// 2 つのコアで、1 枚の絵（マンデルブロ集合）を分けて計算し、小さな LCD に出す
// ボタンを押すたびに、分け方が変わる。計算している間、コア 0 は GP6、コア 1 は GP7 の LED をつける
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/spi.h"

#define PIN_BUSY0  6        // コア 0 が計算中の LED。コア 1 は次の GP7
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define PIN_BLK    36       // ここから下は LCD（ST7789、240 × 240）
#define PIN_CS     37
#define PIN_SCL    38
#define PIN_SDA    39
#define PIN_DC     40
#define PIN_RES    41

#define SIZE  240           // 画面の幅と高さ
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
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(half C CXX ASM)
pico_sdk_init()

add_executable(half main.c)
target_link_libraries(half pico_stdlib pico_multicore hardware_spi)
pico_enable_stdio_usb(half 1)
pico_add_extra_outputs(half)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/split -B build/split -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/split
```

`build/split/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムの 2 つのコアを、PC 上の模擬実行で動かし、確かめています。</b> LCD へ送ったデータを絵に戻したところ、3 つの分け方で、1 点も違わない同じ絵になりました。実機での動作と時間は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>LCD へ送る時間は、短くなりません。</b> 線は 1 組なので、送るのはコア 0 だけです。1 枚で約 25 ミリ秒かかります。計算をいくら速くしても、この時間は残ります。
- <b>LCD は、2 つのコアから同時に触らないでください。</b> 命令とデータが混ざり、画面が乱れます。どちらか片方を係に決めます。
- <b>終わりを、必ず待ちます。</b> コア 1 の返事を待たずに絵を送ると、まだ計算していない行が黒いまま出ます。
- <b>細かくしすぎても、損をします。</b> 1 点ずつ取り合うと、番号を取る手間のほうが目立ってきます。1 つ分の仕事が、取る手間よりずっと長くなるように分けます。
- <b>色が反対に見えたら、LCD の設定を変えます。</b> 白と黒が逆なら、`lcd_init()` の `0x21` を `0x20` にしてください。LCD の種類によって違います。

---

[サンプルの一覧へ戻る](../../README.md)
