# Arm と RISC-V

> [!WARNING]
> Pico 2 の実機で動きました（2027 年 1 月 1 日。ボタンと LED は配線せず、チップの中で押したことにして確かめました）。RP2350Bボードの実機では、まだ確かめていません。

2 コア特集の番外編です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/multicore/riscv/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの 2 つのコアが、Arm と RISC-V に入れ替わる絵。GP6 と GP7 から線が出て、左の 2 つの LED につながる。下にボタンがある" width="420">

RP2350 には、CPU が 4 つ入っています。Arm Cortex-M33 が 2 つと、RISC-V Hazard3 が 2 つです。動くのは 2 つで、起動するときに、どちらの組を使うかが決まります。

同じ C のプログラムを両方で動かして、得意なことの違いを比べます。

絵はイメージです。抵抗と GND の配線は省いています。

## 同じ計算を、どう動かすか

C の 1 行が、CPU の命令にどう変わるかを見ます。命令の並びと数は、下のサンプルを実際にビルドしたものです。図は、小数の掛け算の例です。

<img src="img/2_try.webp" alt="小数の掛け算 1 回は、Arm が 1 命令、RISC-V が 34 命令になる図" width="760">

## 得意なことが違う

どちらも 32 ビットで、最大 150 MHz です。足し算や掛け算、メモリの読み書きなら、大きな差は出にくい作りです。

- <b>小数は、Arm</b> Arm には、float を計算する回路（FPU）があります。double を助ける回路も使えます。RISC-V にはどちらもないので、整数の命令を何十個も使って計算します。
- <b>ビットの操作は、RISC-V</b> 「1 のビットを数える」「逆のビットだけ残す」などの命令がそろっています。暗号や圧縮、画像のマスクでよく使う計算です。
- <b>安全な起動は、Arm</b> 署名のあるプログラムだけを動かすセキュアブートは、Arm だけの機能です。オンにすると、RISC-V は使えなくなります。

## 何倍違うか

サンプルは、3 種類の計算を 1 コアと 2 コアで動かして、時間を測ります。

| 計算 | 答え | しくみからの予想 | Pico 2 での実測、Arm | Pico 2 での実測、RISC-V |
|---|---|---|---|---|
| 素数を数える（整数） | 9591 個 | Arm が速い | 146.5 / 74.4 | 209.2 / 105.2 |
| マンデルブロ集合（小数） | 合計 21184 回 | Arm がずっと速い | 2.7 / 1.6 | 58.0 / 34.2 |
| 1 のビットを数える | 3199973 個 | RISC-V が速い | 41.5 / 18.9 | 5.4 / 2.7 |

数は、1 コア / 2 コアのミリ秒です。小数は Arm が約 21 倍、1 のビットは RISC-V が約 8 倍速い結果でした。

<b>迷ったら、Arm で始めてください。</b> 何も設定しなければ Arm になり、情報も多くあります。RISC-V は、CPU のしくみを学びたいときや、ほかの RISC-V マイコンとプログラムを共通にしたいときに向いています。

## 切り替えは、書き込むだけ

どちらの CPU 用かは、プログラムのファイルに書いてあります。RP2350 の中の起動プログラムがそれを見て、違っていれば、CPU を切り替えて起動し直します。ボードの設定や、部品の変更は要りません。

### 1. ビルドを 2 回する

変えるのは、CMake に渡す `PICO_PLATFORM` だけです。Arm は `rp2350-arm-s`、RISC-V は `rp2350-riscv` です。コンパイラも、それぞれ用のものを使います。

### 2. UF2 を書き込む

BOOT ボタンを押しながらつなぎ、UF2 ファイルをコピーします。Arm 用なら GP6、RISC-V 用なら GP7 の LED がつきます。

C だけで書いたプログラムなら、ほとんど書き換えずに動きます。この特集の 1〜6 回目のサンプルも、そのまま RISC-V 用にビルドできました。片方のコアだけを RISC-V にすることもできます。プログラムは 2 つ要ります。やり方は、[`mixed/`](../../mixed) にあります。

## 配線

[1〜3 回目](../first/README.md)と同じです。LED 2 個と 1 kΩ の抵抗 2 本、ボタン 1 個で試せます。

<img src="img/3_wire.webp" alt="GP6 から 1 kΩ と「Arm で光る」の LED を通って GND へ。GP7 から 1 kΩ と「RISC-V で光る」の LED を通って GND へ。ボタンは GP16 と GND の間" width="760">

## プログラム

ボタンを押すたびに、計算の種類が変わります。1 コアと 2 コアの答えが合うと、使っている CPU の LED がつきます。時間は USB で PC に送ります。

### [main.c](main.c)

```c
// 同じプログラムを、Arm と RISC-V の両方で動かして、かかる時間を比べる
// ボタンを押すたびに、種目が変わる。Arm なら GP6、RISC-V なら GP7 の LED がつく
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"

#define PIN_ARM    6        // Arm で動いているときの LED
#define PIN_RISCV  7        // RISC-V で動いているときの LED
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ

#ifdef __riscv              // コンパイラが、RISC-V 用のときだけ決めてくれる名前
  #define CPU     "RISC-V"
  #define PIN_LED PIN_RISCV
#else
  #define CPU     "Arm"
  #define PIN_LED PIN_ARM
#endif

enum { PRIME, FLOAT, BITS, JOBS };
static const char *const name[JOBS] = { "素数を数える（整数）", "マンデルブロ集合（小数）", "1 のビットを数える" };

// n が素数なら 1。割り算をくり返す
static uint32_t is_prime(uint32_t n) {
  for (uint32_t d = 3; d * d <= n; d += 2)
    if (n % d == 0) return 0;
  return 1;
}

// 1 点の計算。小数の掛け算と足し算をくり返し、何回で外へ出るかを返す
static uint32_t escape(float cx, float cy) {
  float x = 0, y = 0;
  uint32_t n = 0;
  for (; n < 50 && x * x + y * y < 4; n++) {
    float next = x * x - y * y + cx;
    y = 2 * x * y + cy;
    x = next;
  }
  return n;
}

// from から step おきに計算する。1 コアなら step は 1、2 コアなら 2
static uint32_t work(uint32_t what, uint32_t from, uint32_t step) {
  uint32_t sum = 0;
  switch (what) {
    case PRIME:                                     // 3 から 99999 までの奇数を調べる
      for (uint32_t i = from; i < 49999; i += step) sum += is_prime(3 + 2 * i);
      break;
    case FLOAT:                                     // 48 × 32 点
      for (uint32_t i = from; i < 48 * 32; i += step)
        sum += escape((float)(i % 48) / 16 - 2.25f, (float)(i / 48) / 12 - 1.25f);
      break;
    case BITS:
      for (uint32_t i = from; i < 200000; i += step) sum += (uint32_t)__builtin_popcount(i * 2654435761u);
      break;
  }
  return sum;
}

static void core1_main(void) {
  while (true) {
    uint32_t what = multicore_fifo_pop_blocking();      // コア 0 からの合図を待つ
    multicore_fifo_push_blocking(work(what, 1, 2));     // 奇数番目を計算して、答えを返す
  }
}

int main(void) {
  stdio_init_all();
  gpio_init_mask(1u << PIN_ARM | 1u << PIN_RISCV);
  gpio_set_dir_out_masked(1u << PIN_ARM | 1u << PIN_RISCV);
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  multicore_launch_core1(core1_main);

  for (uint32_t what = PRIME;; what = (what + 1) % JOBS) {
    gpio_put(PIN_LED, false);                           // 計算中は消す
    uint32_t t0 = time_us_32();
    uint32_t one = work(what, 0, 1);                    // 1 コアで全部
    uint32_t t1 = time_us_32();
    multicore_fifo_push_blocking(what);                 // 2 コアで半分ずつ
    uint32_t two = work(what, 0, 2);
    two += multicore_fifo_pop_blocking();
    uint32_t t2 = time_us_32();
    gpio_put(PIN_LED, one == two);                      // 2 つの答えが合ったら、つける

    printf("%s: %s 答え %lu / %lu、1 コア %lu、2 コア %lu マイクロ秒\n", CPU, name[what], (unsigned long)one,
           (unsigned long)two, (unsigned long)(t1 - t0), (unsigned long)(t2 - t1));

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
project(duel C CXX ASM)
pico_sdk_init()

add_executable(duel main.c)
target_compile_options(duel PRIVATE -ffp-contract=off)    # 小数の丸め方を、両方の CPU でそろえる
target_link_libraries(duel pico_stdlib pico_multicore)
pico_enable_stdio_usb(duel 1)
pico_add_extra_outputs(duel)
```

</details>

### 2 つの CPU 用にビルドする

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
# Arm 用
export PICO_TOOLCHAIN_PATH=（arm-none-eabi-gcc のフォルダー）
cmake -S multicore/riscv -B build/arm -G Ninja -DPICO_PLATFORM=rp2350-arm-s -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/arm

# RISC-V 用
export PICO_TOOLCHAIN_PATH=（riscv32-unknown-elf-gcc のフォルダー）
cmake -S multicore/riscv -B build/riscv -G Ninja -DPICO_PLATFORM=rp2350-riscv -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/riscv
```

`build/arm/` と `build/riscv/` にできた `.uf2` のうち、試したいほうを BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

RISC-V 用のコンパイラは、Raspberry Pi の [pico-sdk-tools](https://github.com/raspberrypi/pico-sdk-tools/releases) にあります。ここでは、両方とも GCC 15.2 を使いました。

<b>この例は、ビルドしたプログラムを、Arm 用と RISC-V 用の両方とも PC 上の模擬実行で動かし、確かめています。</b> 3 種類の計算は、1 コアでも 2 コアでも、どちらの CPU でも同じ答えになりました。答えは、別に書いた Python の計算とも合っています。何倍違うかは、Pico 2 の実機で測りました。RP2350Bボードの値は、試作品で測ってからお知らせします。

## 使う前に知っておきたいこと

- <b>小数の答えは、最後の桁がずれることがあります。</b> Arm には、掛け算と足し算をまとめて行う命令があり、丸める回数が変わるためです。サンプルでは `-ffp-contract=off` で止めて、答えをそろえています。止めないほうが、Arm は速くなることがあります。
- <b>CPU の命令を直接書いた所は、動きません。</b> `__asm` の中身や、Arm 用の `arm_math.h`、`SCB` などを使っていれば、書き直しが要ります。分けたいときは `#ifdef __riscv` を使います。
- <b>OTP の設定は、変えなくて大丈夫です。</b> 最初に起動する CPU を変える設定もありますが、OTP は一度書くと元に戻せません。UF2 を書き込むだけで切り替わるので、ふつうは要りません。
- <b>Windows では、コンパイラを浅いフォルダーに置きます。</b> 深い場所に置くと、`c++config.h` が見つからないというエラーになります。ファイルの場所が長くなりすぎるためで、`C:\riscv` などに置けば、起きなくなります。
- <b>デバッガーの設定も、切り替えます。</b> SWD の配線は同じですが、OpenOCD と GDB は RISC-V 用のものを使います。

---

[サンプルの一覧へ戻る](../../README.md)
