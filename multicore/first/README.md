# 2 つ目のコアを動かす

> [!WARNING]
> Pico 2 の実機で動きました（2027 年 1 月 1 日。ボタンと LED は配線せず、チップの中で押したことにして確かめました）。RP2350Bボードの実機では、まだ確かめていません。

2 コア特集の 1 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードのチップの中に、コア 0 とコア 1 が並んでいる絵。GP6 と GP7 から線が出て、左の 2 つの LED につながる。下にボタンがある" width="420">

RP2350 には、CPU が 2 つ入っています。それぞれをコアと呼びます。何もしなければ、動くのは 1 つだけです。

もう 1 つは、たった 1 行で動き出します。重い計算をしている横で、LED をきっちり点滅させてみましょう。

絵はイメージです。抵抗と GND の配線は省いています。

## 計算が長いと、点滅が待たされる

LED を 0.25 秒ごとに切り替えたいのに、同じ CPU が重い計算もしています。計算が終わるまで、時計を見に行けません。ホームページ版では、計算の長さを変えて比べられます。

<img src="img/2_try.webp" alt="コア 1 つで両方、コア 0 が計算と点滅の両方をする様子。横が時間、コア 2 つで分担、コア 0 が計算、コア 1 が点滅をする様子。横が時間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/multicore/#try)

緑の箱が 1 回の計算、縦の線が点滅を切り替えた瞬間です。「計算」の LED は、計算が 1 回終わるたびに、ついたり消えたりします。

## 関数を 1 つ、渡すだけ

電源を入れると、コア 0 が `main()` を始めます。コア 1 は、仕事をもらうまで眠っています。

- <b>1. 仕事を関数に書く</b> コア 1 にさせたいことを、`while (true)` の入った普通の関数にします。
- <b>2. 渡して起こす</b> `multicore_launch_core1(関数)` を呼ぶと、コア 1 がその関数を始めます。
- <b>3. あとは同時に進む</b> コア 0 は待たずに次の行へ進みます。交代しているのではなく、本当に同時です。

## 別々の物と、共有する物

2 つのコアは同じ力を持つ双子ですが、まわりの部品は 1 組しかありません。

### コアごとに別々

|  |  |
|---|---|
| 計算する所 | レジスタと、小数の計算回路 |
| スタック | 関数の中の変数を置く場所 |
| 割り込みの受付 | 設定したほうのコアだけが呼ばれる |

### 2 つで共有

|  |  |
|---|---|
| メモリ | RAM とフラッシュ。グローバル変数は、どちらからも見える |
| GPIO | どちらのコアからでも、どのピンでも動かせる |
| まわりの回路 | タイマー、UART、USB、PIO、DMA など |

グローバル変数がどちらからも見えるのは便利ですが、両方から書き換えると数が合わなくなります。この落とし穴は、[3 回目](../race/README.md)で取り上げます。

## PIO と、どう使い分ける？

PIO も、CPU の横で勝手に動く回路です。得意なことが違います。

|  | PIO | 2 つ目のコア |
|---|---|---|
| 得意 | 決まった形の信号を、1 クロックの単位で出し入れする | 考える、計算する、場合分けする |
| 書き方 | 専用の命令。1 組で 32 個まで | いつもの C 言語。長さはメモリの許す限り |
| 数 | 同時に 12 個 | 1 つ |

点滅だけなら、PIO でもタイマーの割り込みでもできます。ここでは違いが目で見えるように、点滅をコア 1 の仕事にしました。通信の解読や、画面を描く計算のように、長くて複雑な仕事でこそ 2 つ目のコアが生きます。

## 配線

LED 2 個と抵抗 2 本、ボタン 1 個で試せます。ピンの横の数字は、ボードのピン番号です。

<img src="img/3_wire.webp" alt="GP6 から 1 kΩ と計算の LED を通って GND へ。GP7 から 1 kΩ と点滅の LED を通って GND へ。ボタンは GP16 と GND の間" width="760">

### LED には向きがある

長い足を抵抗の側、短い足を GND の側につなぎます。抵抗は 1 kΩ で、流れるのは 1〜2 mA ほどです。

### 波形でも見られる

オシロスコープがあれば、GP7 を見てください。ボタンを押すたびに、そろった波と乱れた波が切り替わります。

## プログラム

電源を入れると、2 コアで始まります。ボタンを押すと、いまの計算が終わったところで 1 コアに変わり、点滅が乱れます。もう一度押すと戻ります。計算の結果と時間は、USB で PC に送ります。

### [main.c](main.c)

```c
// 重い計算をしながら、LED を 0.25 秒ごとに点滅させる
// ボタンを押すたびに、「コア 1 つで両方」と「コア 2 つで分担」が切り替わる
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_CALC   6        // 計算が 1 回終わるたびに、ついたり消えたりする LED
#define PIN_BLINK  7        // 0.25 秒ごとに点滅させたい LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define BLINK_US   250000   // 点滅の間隔 (マイクロ秒)

static volatile bool two_cores = true;      // 点滅をコア 1 にまかせるか
static volatile bool pressed;

// 重い計算: limit より小さい素数を数える
static uint count_primes(uint limit) {
  uint count = 1;                           // 2 の分
  for (uint n = 3; n < limit; n += 2) {
    bool prime = true;
    for (uint d = 3; d * d <= n; d += 2) {
      if (n % d == 0) { prime = false; break; }
    }
    if (prime) count++;
  }
  return count;
}

// コア 1 の仕事: 時計を見て待ち、点滅させる。これだけ
static void core1_main(void) {
  absolute_time_t next = get_absolute_time();
  while (true) {
    next = delayed_by_us(next, BLINK_US);
    busy_wait_until(next);
    if (two_cores) gpio_xor_mask(1u << PIN_BLINK);
  }
}

// コア 1 つのとき: 計算の合間に時計を見て、時間が来ていたら点滅させる
static void blink_if_due(void) {
  static uint32_t last;
  if (time_us_32() - last < BLINK_US) return;
  last = time_us_32();
  gpio_xor_mask(1u << PIN_BLINK);
}

// 計算の途中でも、ボタンを押したことを覚えておく。50 ミリ秒以内のばたつきは無視する
static void on_button(uint pin, uint32_t events) {
  static uint32_t last;
  uint32_t now = time_us_32();
  if (now - last > 50000 && !gpio_get(pin)) pressed = true;
  last = now;
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_CALC | 1u << PIN_BLINK);
  gpio_set_dir_out_masked(1u << PIN_CALC | 1u << PIN_BLINK);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  gpio_set_irq_enabled_with_callback(PIN_BUTTON, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, true, on_button);

  multicore_launch_core1(core1_main);       // ここから、コア 1 も動き出す

  static const uint limit[4] = { 100000, 400000, 200000, 300000 };     // 計算の長さは、まちまち
  for (uint i = 0;; i = (i + 1) % 4) {
    uint32_t t = time_us_32();
    uint n = count_primes(limit[i]);
    gpio_xor_mask(1u << PIN_CALC);
    printf("%s: %u までに素数は %u 個、%lu ミリ秒\n", two_cores ? "2 コア" : "1 コア",
           limit[i], n, (unsigned long)(time_us_32() - t) / 1000);
    if (!two_cores) blink_if_due();
    if (pressed) {
      pressed = false;
      two_cores = !two_cores;
    }
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(two_cores C CXX ASM)
pico_sdk_init()

add_executable(two_cores main.c)
target_link_libraries(two_cores pico_stdlib pico_multicore)
pico_enable_stdio_usb(two_cores 1)
pico_add_extra_outputs(two_cores)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/first -B build/first -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/first
```

`build/first/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、素数の数、コア 1 の点滅の間隔、1 コアのときの乱れ、ボタンのばたつきの処理を確かめています。</b> 計算 1 回の時間（約 0.1〜0.9 秒）は、命令の数からの見積もりです。RP2350Bボードでの動作と時間は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>コア 1 のスタックは、初めは 2 KB です。</b> 関数の中に大きな配列を置くと、あふれて止まります。配列は `static` にするか、`multicore_launch_core1_with_stack()` で広い場所を渡します。
- <b>割り込みは、設定したコアで動きます。</b> この例ではボタンの設定を `main()` でしているので、ボタンの処理はコア 0 が受け持ちます。コア 1 で受けたいときは、コア 1 の関数の中で設定します。
- <b>2 つのコアが同時に GPIO を動かしても、だいじょうぶです。</b> `gpio_xor_mask()` は、「このピンを反転して」と 1 回で頼む命令だからです。ふつうの変数は、読んで、足して、書き戻すので、こうはいきません。
- <b>フラッシュに書き込むときは、もう片方を止める必要があります。</b> プログラムもフラッシュから読んでいるからです。くわしくは [6 回目](../limits/README.md)で取り上げます。

---

[サンプルの一覧へ戻る](../../README.md)
