# 速くならないとき

> [!WARNING]
> Pico 2 の実機で動きました（2027 年 1 月 1 日。ボタンと LED は配線せず、チップの中で押したことにして確かめました）。RP2350Bボードの実機では、まだ確かめていません。

2 コア特集の 6 回目です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/limits/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの 2 つのコアが、RAM の区画を読みに行く絵。GP6 と GP7 から線が出て、左の 2 つの LED につながる。下にボタンがある" width="420">

仕事をきれいに半分に分けても、2 倍速くならないことがあります。コアは 2 つでも、メモリの出入口は 2 つのコアで使うからです。

わざと取り合いを起こして、何倍になるかを測ります。原因がわかれば、置き場所を変えるだけで解決することもあります。

絵はイメージです。抵抗と GND の配線は省いています。

## 1 つの区画は、1 度に 1 つのコアだけ

RP2350 の大きな RAM は、4 つずつの区画に分かれています。番地が 4 進むと、次の区画に移ります。下の図は、2 つのコアが、同じ区画を 12 回ずつ読む様子です。1 ますが 1 クロック、数字は区画の番号です。

<img src="img/2_try.webp" alt="2 つのコアが同じ区画を交互に待ちながら読み、24 クロックかかる図" width="760">

## 速くならない、3 つの原因

コアを増やしても増えない物を、2 つのコアで取り合っています。

- <b>RAM の同じ区画</b> 毎クロック同じ区画を読むと、交互に待ちます。ふつうの読み方なら自然にばらけるので、困ることはあまりありません。
- <b>フラッシュ</b> プログラムと `const` の表は、外のフラッシュにあります。一度読んだ所は 16 KB のキャッシュに残りますが、外れると、1 組の線の順番待ちになります。
- <b>鍵</b> 鍵をかけている間は、もう片方は進めません。鍵の中の仕事が長いほど、1 コアのときに近づきます。[3 回目](../race/README.md)の「別々に数える」が効くのは、このためです。

## 何倍になるか

サンプルは、2 つのコアに同じ量の仕事をさせて、1 コアの何倍の量が進むかを測ります。2 倍なら、取り合いはありません。

| 仕事 | 取り合う物 | しくみからの予想 | Pico 2 での実測 | 対策 |
|---|---|---|---|---|
| 計算だけ | なし | 2 倍 | 2.00 倍 | — |
| RAM の同じ区画を読む | 区画の出入口 | 1 倍に近い | 1.09 倍 | 置き場所をずらす |
| RAM の別の区画を読む | なし | 2 倍 | 1.99 倍 | — |
| フラッシュを飛び飛びに読む | フラッシュの線 | 1 倍に近い | 1.05 倍 | よく使う表を RAM に置く |
| 1 つの鍵を取り合う | 鍵 | 1 倍以下のことも | 1.35 倍 | 別々に計算し、最後に合わせる |

実測は、Pico 2（150 MHz）で測った 1 枚分の値です。

<b>まず測って、それから対策します。</b> ふつうの計算では、この例ほどはっきり遅くなりません。2 倍に届かないときに、上から順に疑ってください。

## フラッシュに書く間は、もう片方も止まる

フラッシュは、書いている間は読めません。プログラムもフラッシュから読むので、書く間に動き続けると、暴走します。そこで SDK の `flash_safe_execute()` は、もう片方のコアを RAM の中で待たせてから書きます。

<img src="img/3_flash.webp" alt="コア 0 がフラッシュを消して書く約 45 ミリ秒の間、2 ミリ秒ごとに動いていたコア 1 が止まる図" width="748">

黄色の線は、[前の回](../dedicated/README.md)のモーターの 1 歩です。4 KB を消す時間は、このボードのフラッシュ（GD25Q128E）で、ふつう 45 ミリ秒、長いと 300 ミリ秒です。Pico 2 では、コア 1 が約 34.5 ミリ秒 止まりました（フラッシュの種類が違います）。その間、モーターは止まります。

### 止まってよいときに書く

設定の保存は、モーターを止めたあとや、電源を切る操作のときにまとめます。

### 止められない仕事は、PIO に

PIO は、フラッシュを使わずに動きます。送るデータを DMA で RAM から渡しておけば、書いている間も信号は途切れません。

## 配線

[1〜3 回目](../first/README.md)と同じです。LED 2 個と 1 kΩ の抵抗 2 本、ボタン 1 個で試せます。

<img src="img/4_wire.webp" alt="GP6 から 1 kΩ と「速い」の LED を通って GND へ。GP7 から 1 kΩ と「遅い」の LED を通って GND へ。ボタンは GP16 と GND の間" width="760">

## プログラム

ボタンを押すたびに、6 つの仕事を順に試します。1.8 倍以上なら「速い」、それより遅ければ「遅い」の LED がつきます。6 つ目はフラッシュへの書き込みで、コア 1 が止まった時間を測ります。くわしい数字は、USB で PC に送ります。

### [main.c](main.c)

```c
// 2 つのコアで同じ量の仕事をして、1 コアの何倍の量が進むかを測る
// ボタンを押すたびに、仕事が変わる。1.8 倍以上なら GP6、それより遅ければ GP7 の LED をつける
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/critical_section.h"
#include "pico/flash.h"
#include "pico/multicore.h"
#include "hardware/flash.h"

#define PIN_FAST   6        // 速くなったときの LED
#define PIN_SLOW   7        // 速くならないときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TIMES      800000   // コア 1 つが、くり返す回数
#define SAVE_AT    (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)     // 書き込む場所。フラッシュの最後の 4 KB

enum { CALC, SAME, APART, FLASH, LOCKED, WATCH, JOBS };
static const char *const name[JOBS] = {
  "計算だけ", "RAM の同じ区画を読む", "RAM の別の区画を読む", "フラッシュを飛び飛びに読む", "1 つの鍵を取り合う", "フラッシュに書く"
};

static volatile uint32_t table[128] __attribute__((aligned(16)));   // 番地が 4 進むと、次の区画に移る。区画は 4 つ
static critical_section_t lock;
static volatile uint32_t count;

// コア 1 への合図。フラッシュに書くとき、SDK が FIFO を使うので、ここでは変数で伝える
static volatile uint32_t job, order, finished;
static volatile bool watching;
static volatile uint32_t longest;           // コア 1 が止まっていた、一番長い時間

// 1 つのコアの仕事。両方のコアが、同じ量をこなす
static __force_inline void work(uint what, uint core) {
  uint32_t x = core + 1;
  switch (what) {
    case CALC:
      for (uint i = 0; i < TIMES; i++) {
        x = x * 1664525 + 1013904223;
        __asm volatile("" : "+r"(x));             // 計算が省かれないようにする
      }
      break;
    case SAME:
    case APART: {
      volatile uint32_t *p = table + (what == APART ? core : 0);
      for (uint i = 0; i < TIMES / 32; i++) {
        #pragma GCC unroll 32                       // 読む命令を 32 個並べて、休まず読む
        for (uint k = 0; k < 128; k += 4) p[k];     // 16 番地ずつ進むと、いつも同じ区画になる
      }
      break;
    }
    case FLASH:
      for (uint i = 0; i < TIMES / 16; i++) {       // 1 MB の中から、でたらめな場所を読む
        x = x * 1664525 + 1013904223;
        *(volatile uint32_t *)(XIP_BASE + (x >> 12 & ~3u));
      }
      break;
    case LOCKED:
      for (uint i = 0; i < TIMES / 16; i++) {
        critical_section_enter_blocking(&lock);
        count++;
        critical_section_exit(&lock);
      }
      break;
    case WATCH:                                     // 時計を見続け、飛んだ時間を調べる
      longest = 0;
      for (uint32_t last = time_us_32(); watching;) {
        uint32_t now = time_us_32();
        if (now - last > longest) longest = now - last;
        last = now;
      }
      break;
  }
}

// 命令を読む場所が重ならないように、コアごとに別の小さな RAM（各 4 KB）に置く
static void __noinline __scratch_y("work0") work0(uint what) { work(what, 0); }
static void __noinline __scratch_x("work1") work1(uint what) { work(what, 1); }

static void core1_main(void) {
  flash_safe_execute_core_init();           // フラッシュに書く間、SDK がこのコアを止められるようにする
  for (uint32_t seen = 0;;) {
    while (order == seen) tight_loop_contents();
    seen = order;
    work1(job);
    finished = seen;
  }
}

static uint32_t measure(uint what, bool both) {
  uint32_t t = time_us_32();
  job = what;
  if (both) order++;
  work0(what);
  while (finished != order) tight_loop_contents();
  return time_us_32() - t;
}

// この中を動かしている間、コア 1 は止まり、割り込みも入らない
static void save(void *data) {
  flash_range_erase(SAVE_AT, FLASH_SECTOR_SIZE);
  flash_range_program(SAVE_AT, data, FLASH_PAGE_SIZE);
}

static bool run_write(void) {
  static uint8_t data[FLASH_PAGE_SIZE];
  data[0]++;
  watching = true;
  job = WATCH;
  order++;                                  // コア 1 に、時計を見張らせる
  sleep_ms(10);
  int result = flash_safe_execute(save, data, 1000);
  sleep_ms(10);
  watching = false;
  while (finished != order) tight_loop_contents();
  bool ok = result == PICO_OK && !memcmp((const void *)(XIP_BASE + SAVE_AT), data, sizeof data);
  printf("%s: %s。コア 1 は %lu マイクロ秒 止まった\n", name[WATCH], ok ? "成功" : "失敗", (unsigned long)longest);
  return longest < 100;
}

static bool run(uint what) {
  uint32_t one = measure(what, false), two = measure(what, true);
  uint32_t speed = 200 * one / two;         // 2 倍の量をこなしたので、2 を掛ける
  printf("%s: 1 コア %lu、2 コア %lu マイクロ秒。%lu.%02lu 倍\n", name[what], (unsigned long)one,
         (unsigned long)two, (unsigned long)speed / 100, (unsigned long)speed % 100);
  return speed >= 180;
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_FAST | 1u << PIN_SLOW);
  gpio_set_dir_out_masked(1u << PIN_FAST | 1u << PIN_SLOW);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  critical_section_init(&lock);
  multicore_launch_core1(core1_main);

  for (uint what = CALC;; what = (what + 1) % JOBS) {
    bool fast = what == WATCH ? run_write() : run(what);
    gpio_put(PIN_FAST, fast);
    gpio_put(PIN_SLOW, !fast);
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
project(slow C CXX ASM)
pico_sdk_init()

add_executable(slow main.c)
target_link_libraries(slow pico_stdlib pico_multicore pico_flash hardware_flash)
pico_enable_stdio_usb(slow 1)
pico_add_extra_outputs(slow)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S multicore/limits -B build/limits -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/limits
```

`build/limits/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムの 2 つのコアを、PC 上の模擬実行で動かし、確かめています。</b> 2 つのコアが同じ量の仕事をすること、読む区画がねらいどおりなこと、書いている間はコア 1 が RAM の中で待つことを確かめました。何倍になるかは、Pico 2 の実機で測りました。RP2350Bボードの値は、試作品で測ってからお知らせします。

## 使う前に知っておきたいこと

- <b>サンプルは、フラッシュの最後の 4 KB を消します。</b> 6 つ目の仕事をするたびに、1 回書きます。そこに大事なデータを置いているときは、`SAVE_AT` を変えてください。
- <b>コア 1 にも、準備が要ります。</b> コア 1 で `flash_safe_execute_core_init()` を呼んでおかないと、書き込みは断られます（`PICO_ERROR_NOT_PERMITTED`）。
- <b>FIFO とは、一緒に使えません。</b> SDK は、もう片方を止める合図に FIFO を使います。準備をしたコアあての FIFO は、SDK が先に読んで捨てます。[2 回目](../talk/README.md)の FIFO で話すプログラムは、キューに替えてください。
- <b>書ける回数には、限りがあります。</b> GD25Q128E が保証する書き換えは、同じ場所で 10 万回までです。1 秒に 1 回書くと、約 28 時間で届きます。
- <b>RAM に置いたつもりでも、確かめます。</b> 短い関数は、呼んだ側に埋め込まれて、フラッシュに戻ることがあります。サンプルでは `__noinline` で防いでいます。

---

[サンプルの一覧へ戻る](../../README.md)
