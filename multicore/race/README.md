# 2 コアの落とし穴

> [!WARNING]
> Pico 2 の実機で動きました（2027 年 1 月 1 日。ボタンと LED は配線せず、チップの中で押したことにして確かめました）。RP2350Bボードの実機では、まだ確かめていません。

2 コア特集の 3 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/race/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの 2 つのコアが、同じ数に 1 を足している絵。GP6 と GP7 から線が出て、左の 2 つの LED につながる。下にボタンがある" width="420">

2 つのコアで、同じ数に 1 を足します。100 万回ずつなら、答えは 200 万のはずです。ところが、実際はそれより少なく、しかも動かすたびに違う数になります。

計算が苦手なのではありません。足した分が、途中で消えているのです。わざと壊してから、修正してみましょう。

絵はイメージです。抵抗と GND の配線は省いています。

## 「1 を足す」は、3 手に分かれている

`count++` は 1 行ですが、CPU は「読む、足す、書く」の 3 手で動きます。5 に、2 つのコアが 1 回ずつ足せば 7 です。図は、2 つのコアの手が重なり、1 回分が消えた所です。ホームページ版では、好きな順に進められます。

<img src="img/2_try.webp" alt="コア 0 とコア 1 が、両方とも 5 を読んで 6 を書き、答えが 7 ではなく 6 になった図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/multicore/race/#try)

## くり返すと、どれだけ消える？

同じ 3 手を、2 つのコアで 1000 回ずつくり返します。どちらが先に進むかは、毎回変わります。正しい答えは 2000 です。図の数は模型の一例で、消える割合は実物と違います。

<img src="img/3_many.webp" alt="1000 回ずつ足した答えの表。「そのまま」だけが 2000 より少なく、鍵、アトミック、別々に数える、は 2000" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/multicore/race/#many)

## この間違いは、見つけにくい

文法は正しく、警告も出ません。片方のコアだけなら、いつも正しく動きます。

- <b>たまにしか起きない</b> 重なったときだけ消えます。机の上では動いていたのに、忙しい日に 1 回だけ数がずれる、という形で現れます。
- <b>volatile では防げない</b> `volatile` は「毎回メモリを読み書きする」という約束です。3 手の間に割り込まれるのは、防げません。
- <b>割り込みでも起きる</b> コアが 1 つでも、足している途中に割り込みが入り、同じ数を書き換えれば、同じことになります。

## 修正の方法は 3 つ

どれも答えは合います。違うのは、手間と速さです。命令の数は、サンプルをビルドした結果を数えました。

|  | どう修正する | 1 回の命令 | Pico 2 での実測 | 向く場面 |
|---|---|---| --- |---|
| そのまま | 答えが合わない | 5 個 | 1,001,979（45 ミリ秒） | 1 つのコアだけが書き換える数 |
| 1. 鍵をかける | 使う間、もう片方を待たせる | 20 個と、待ち時間 | 2,000,000（253 ミリ秒） | いくつかの数を、まとめて書き換える |
| 2. アトミック | 途中で邪魔されたら、やり直す足し算 | 7 個と、やり直し | 2,000,000（133 ミリ秒） | 数や旗を 1 つだけ書き換える |
| 3. 別々に数える | 自分の数に足し、最後に合わせる | 5 個 | 2,000,000（35 ミリ秒） | たくさん数えて、答えは最後にほしい |

実測は、2 つのコアで 100 万回ずつ足した答えと時間です。「そのまま」の答えは、動かすたびに変わります。

<b>一番のおすすめは、3 の「分ける」です。</b> 同じ物に触らなければ、鍵も要らず、待つこともありません。[前の回](../talk/README.md)の FIFO やキューで渡すのも、同じ考え方です。

## 配線

前の 2 回と同じです。LED 2 個と 1 kΩ の抵抗 2 本、ボタン 1 個で試せます。

<img src="img/4_wire.webp" alt="GP6 から 1 kΩ と「合ったら光る」の LED を通って GND へ。GP7 から 1 kΩ と「ずれたら光る」の LED を通って GND へ。ボタンは GP16 と GND の間" width="760">

## プログラム

電源を入れると「そのまま」で足し、ずれた LED がつくはずです。ボタンを押すたびに、鍵、アトミック、別々、と足し方が変わり、また「そのまま」に戻ります。答えと時間は、USB で PC に送ります。

### [main.c](main.c)

```c
// 2 つのコアで、同じ数に 1 を 100 万回ずつ足す。答えは 200 万になるはず
// ボタンを押すたびに、足し方が変わる。合えば GP6 の LED、合わなければ GP7 の LED がつく
#include <stdatomic.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/critical_section.h"
#include "pico/multicore.h"

#define PIN_OK     6        // 答えが合ったときの LED
#define PIN_BAD    7        // 合わなかったときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TIMES      1000000  // コア 1 つが足す回数

enum { PLAIN, LOCK, ATOMIC, SPLIT, WAYS };
static const char *const name[WAYS] = { "そのまま", "鍵をかける", "割り込めない足し算", "別々に数える" };

static volatile uint32_t count;             // 2 つのコアが足していく数
static atomic_uint atomic_count;            // 割り込めない足し算で使う数
static critical_section_t lock;             // 鍵

// 両方のコアが、これを同時に動かす
static void add_many(uint way) {
  volatile uint32_t mine = 0;               // 自分だけの数
  for (uint i = 0; i < TIMES; i++) {
    switch (way) {
      case PLAIN:
        count++;                            // 読む、足す、書く、の 3 つに分かれる
        break;
      case LOCK:
        critical_section_enter_blocking(&lock);     // 鍵が空くまで待って、かける
        count++;
        critical_section_exit(&lock);               // 外す
        break;
      case ATOMIC:
        atomic_fetch_add(&atomic_count, 1);
        break;
      case SPLIT:
        mine++;
        break;
    }
  }
  if (way == SPLIT) {                       // 最後に 1 回だけ、鍵をかけて合わせる
    critical_section_enter_blocking(&lock);
    count += mine;
    critical_section_exit(&lock);
  }
}

// コア 1 の仕事: 合図が来たら足し、終わったら知らせる
static void core1_main(void) {
  while (true) {
    uint32_t way = multicore_fifo_pop_blocking();
    add_many(way);
    multicore_fifo_push_blocking(way);
  }
}

static void run(uint way) {
  count = 0;
  atomic_count = 0;
  uint32_t t = time_us_32();
  multicore_fifo_push_blocking(way);        // コア 1 に合図を送り、
  add_many(way);                            // 自分も同時に足す
  multicore_fifo_pop_blocking();            // コア 1 が終わるのを待つ
  t = time_us_32() - t;

  uint32_t answer = way == ATOMIC ? atomic_count : count;
  bool ok = answer == 2 * TIMES;
  gpio_put(PIN_OK, ok);
  gpio_put(PIN_BAD, !ok);
  printf("%s: %lu (%ld)、%lu ミリ秒\n", name[way], (unsigned long)answer,
         (long)(answer - 2 * TIMES), (unsigned long)t / 1000);
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_OK | 1u << PIN_BAD);
  gpio_set_dir_out_masked(1u << PIN_OK | 1u << PIN_BAD);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  critical_section_init(&lock);
  multicore_launch_core1(core1_main);

  for (uint way = PLAIN;; way = (way + 1) % WAYS) {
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
project(race C CXX ASM)
pico_sdk_init()

add_executable(race main.c)
target_link_libraries(race pico_stdlib pico_multicore)
pico_enable_stdio_usb(race 1)
pico_add_extra_outputs(race)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/race -B build/race -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/race
```

`build/race/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムの 2 つのコアを、PC 上の模擬実行で細かく入れ替えながら動かし、確かめています。</b> 回数を 3000 回ずつに減らし、入れ替え方を変えて 8 回試したところ、「そのまま」は 6000 のはずが 3538〜4924 になり、ほかの 3 つはすべて 6000 でした。RP2350Bボードでの答えと時間は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>鍵をかける時間は、短くします。</b> この例の鍵（`critical_section`）は、かけている間、そのコアの割り込みも止めます。中で `printf()` や `sleep_ms()` を呼ばないでください。長くかかる仕事には、`mutex` を使います。
- <b>読むときも、鍵が要ることがあります。</b> 「時」と「分」のように組になった数は、片方だけ新しい、という半端な状態で読まれることがあります。書く側と読む側の両方で、同じ鍵をかけます。
- <b>鍵を 2 つ使うなら、かける順番をそろえます。</b> 片方が A から、もう片方が B からかけると、お互いに相手を待って、両方止まります。
- <b>GPIO の命令は、そのまま使えます。</b> `gpio_put()` や `gpio_xor_mask()` は、1 回で頼む専用の回路を使うので、2 つのコアから別々のピンを動かしても、消えることはありません。

---

[サンプルの一覧へ戻る](../../README.md)
