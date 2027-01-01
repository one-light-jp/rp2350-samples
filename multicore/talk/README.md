# コアどうしで話す

> [!WARNING]
> Pico 2 の実機で動きました（2027 年 1 月 1 日。ボタンと LED は配線せず、チップの中で押したことにして確かめました）。RP2350Bボードの実機では、まだ確かめていません。

2 コア特集の 2 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/talk/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードのチップの中で、コア 1 からコア 0 へ用件が渡っている絵。GP6 と GP7 から線が出て、左の 2 つの LED につながる。下にボタンがある" width="420">

仕事を分けたら、次は連絡が要ります。片方がボタンを見張り、もう片方が返事をする、という分担を考えてみましょう。

用件は、2 つのコアの間にある箱に入れて渡します。相手が忙しくても、順番どおりに待っていてくれます。

絵はイメージです。抵抗と GND の配線は省いています。

## 押した長さを、箱に入れて渡す

コア 1 が、ボタンを押した長さを測って箱に入れ、コア 0 が 1 つずつ取り出して、同じ長さだけ LED をつけます。図は、すばやく何度も押して、箱がいっぱいになった所です。ホームページ版では、自分で押して試せます。

<img src="img/2_try.webp" alt="FIFO の 4 個の箱に、押した長さの数が入っている図。コア 1 が見張り、コア 0 が返事をする" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/multicore/talk/#try)

## 変数 1 つでは、前の用件が消える

グローバル変数は、どちらのコアからも見えます。それなら、変数に書いておくだけでよさそうです。でも、困ることが 3 つあります。

- <b>読む前に、上書きされる</b> コア 0 が忙しい間に 2 回目が来ると、1 回目は消えます。
- <b>新しいかどうか、わからない</b> 同じ値が入っていたとき、2 回来たのか、前のままなのかを見分けられません。
- <b>ずっと見張ることになる</b> いつ届くかわからないので、何度も読みに行きます。

箱を使えば、この 3 つがまとめて片づきます。空のときは眠って待ち、入ったら起こしてもらえます。

## FIFO とキュー、どちらを使う？

先に入れた物が先に出てくるのは、どちらも同じです。違うのは、大きさと、どこにあるかです。

|  | FIFO | キュー |
|---|---|---|
| どこにある | チップの中の専用の回路 | メモリの中。Pico SDK のプログラム |
| 渡せる物 | 32 ビットの数を 1 つずつ | 構造体など、好きな大きさ |
| 入る数 | 片道 4 個 | 作るときに決める |
| 向く場面 | 番号や合図を、すばやく渡す | まとまった用件を、余裕を持ってためる |

FIFO は行きと帰りで 1 本ずつあるので、返事も送れます。RP2350 の深さは 4 個で、前の世代の RP2040（8 個）より浅くなっています。迷ったら、キューから始めるのがおすすめです。

## 配線

[前の回](../first/README.md)と同じです。LED 2 個と 1 kΩ の抵抗 2 本、ボタン 1 個で試せます。

<img src="img/3_wire.webp" alt="GP6 から 1 kΩ と返事の LED を通って GND へ。GP7 から 1 kΩ とすぐ光る LED を通って GND へ。ボタンは GP16 と GND の間" width="760">

## プログラム

FIFO 版は、押した長さだけを渡します。キュー版は、押す前の間も組にして渡すので、リズムごと返ってきます。手拍子のように押してみてください。

### [fifo.c](fifo.c)

```c
// コア 1 がボタンを見張り、押した長さを FIFO でコア 0 に渡す
// コア 0 は、届いた順に、同じ長さだけ LED をつけて返す
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_REPLY  6        // コア 0 の返事の LED
#define PIN_NOW    7        // 押している間だけつく LED。コア 1 がすぐにつける
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define GAP_MS     200      // 返事と返事の間

// ボタンが level になって、10 ミリ秒続くまで待つ (ばたつきを数えない)
static void wait_button(bool level) {
  uint32_t t = time_us_32();
  while (time_us_32() - t < 10000) {
    if (gpio_get(PIN_BUTTON) != level) t = time_us_32();
  }
}

// コア 1 の仕事: 押した長さを測って、渡す
static void core1_main(void) {
  while (true) {
    wait_button(false);                         // 押すと 0 になる
    gpio_put(PIN_NOW, 1);
    uint32_t t = time_us_32();
    wait_button(true);
    gpio_put(PIN_NOW, 0);
    uint32_t ms = (time_us_32() - t) / 1000;

    if (multicore_fifo_wready()) {              // 空きがあるか
      multicore_fifo_push_blocking(ms);
    } else {
      printf("いっぱいなので、捨てました\n");
    }
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_set_dir_out_masked(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  multicore_launch_core1(core1_main);

  while (true) {
    uint32_t ms = multicore_fifo_pop_blocking();        // 届くまで眠って待つ
    printf("%lu ミリ秒\n", (unsigned long)ms);
    gpio_put(PIN_REPLY, 1);
    sleep_ms(ms);
    gpio_put(PIN_REPLY, 0);
    sleep_ms(GAP_MS);
  }
}
```

### [queue.c](queue.c)

```c
// fifo.c と同じことを、キューで行う。押した長さと、その前の間を組にして渡すので、リズムまで返せる
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/util/queue.h"

#define PIN_REPLY  6        // コア 0 の返事の LED
#define PIN_NOW    7        // 押している間だけつく LED。コア 1 がすぐにつける
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define GAP_MAX    1000     // 間は、長くても 1 秒にする

typedef struct {
  uint32_t gap_ms;          // 前に離してから、押すまで
  uint32_t on_ms;           // 押していた長さ
} press_t;

static queue_t box;         // 2 つのコアの間に置く箱

// ボタンが level になって、10 ミリ秒続くまで待つ (ばたつきを数えない)
static void wait_button(bool level) {
  uint32_t t = time_us_32();
  while (time_us_32() - t < 10000) {
    if (gpio_get(PIN_BUTTON) != level) t = time_us_32();
  }
}

// コア 1 の仕事: 間と長さを測って、渡す
static void core1_main(void) {
  uint32_t released = time_us_32();
  while (true) {
    wait_button(false);
    gpio_put(PIN_NOW, 1);
    uint32_t pushed = time_us_32();
    wait_button(true);
    gpio_put(PIN_NOW, 0);

    press_t p = { (pushed - released) / 1000, (time_us_32() - pushed) / 1000 };
    if (p.gap_ms > GAP_MAX) p.gap_ms = GAP_MAX;
    released = time_us_32();
    if (!queue_try_add(&box, &p)) printf("いっぱいなので、捨てました\n");
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_set_dir_out_masked(1u << PIN_REPLY | 1u << PIN_NOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  queue_init(&box, sizeof(press_t), 32);        // 32 個まで。コア 1 を起こす前に用意する
  multicore_launch_core1(core1_main);

  while (true) {
    press_t p;
    queue_remove_blocking(&box, &p);            // 届くまで眠って待つ
    printf("間 %lu、長さ %lu ミリ秒\n", (unsigned long)p.gap_ms, (unsigned long)p.on_ms);
    sleep_ms(p.gap_ms);
    gpio_put(PIN_REPLY, 1);
    sleep_ms(p.on_ms);
    gpio_put(PIN_REPLY, 0);
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(talk C CXX ASM)
pico_sdk_init()

foreach(name fifo queue)
  add_executable(talk_${name} ${name}.c)
  target_link_libraries(talk_${name} pico_stdlib pico_multicore)
  pico_enable_stdio_usb(talk_${name} 1)
  pico_add_extra_outputs(talk_${name})
endforeach()
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/talk -B build/talk -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/talk
```

`build/talk/` にできた `talk_fifo.uf2` と `talk_queue.uf2` のうち、試したいほう を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムの 2 つのコアを PC 上の模擬実行で同時に動かし、確かめています。</b> ばたつくボタンを 50 回押す台本で、FIFO 版は 34 回返して、連打であふれた 16 回分を捨てました。キュー版は、50 回すべてを順番どおりに返しました。RP2350Bボードでの動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>いっぱいのときにどうするかを、先に決めます。</b> この例では捨てています。`push_blocking` や `queue_add_blocking` なら空くまで待ちますが、その間、ボタンの見張りも止まります。
- <b>お互いに待つと、両方止まります。</b> 2 つの箱がどちらもいっぱいで、両方のコアが「空くまで待つ」と、だれも取り出しません。片方は、待たない書き方にします。
- <b>FIFO は、Pico SDK も使います。</b> コア 1 を起こすときと、フラッシュに書くためにもう片方を止めるときです。フラッシュに書き込むプログラムでは、連絡にはキューを使うのが安全です。
- <b>キューは、コア 1 を起こす前に用意します。</b> `queue_init()` より先にコア 1 が入れようとすると、おかしな動きになります。
- <b>大きなデータは、場所だけを渡します。</b> キューは中身をコピーするので、画像のような物には向きません。置き場所の番号を渡し、受け取った側が使い終わるまで、書き換えないようにします。

---

[サンプルの一覧へ戻る](../../README.md)
