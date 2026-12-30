# PIO でダイヤルを読む

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/encoder/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="つまみの A と B の線が、RP2350Bボードの左側の GP14 と GP15 につながり、回すと画面の数字が変わる絵" width="420">

くるくる回して、音量や数字を変えるつまみ。中身は「ロータリーエンコーダ」という部品で、回すたびに 2 本の線が順番に変わります。

速く回されても、CPU が別の仕事をしていても、PIO が 1 つも逃さず数えます。

絵はイメージです。GND の配線は省いています。

## 前の値と今の値で、向きがわかる

A と B は、少しずれて変わります。右に回すと A が先、左に回すと B が先です。ホームページ版では、1 段ずつ動かして、表のどの番地へ飛ぶかを見られます。カチッと 1 目盛り回すと、4 段進みます。

<img src="img/2_turn.webp" alt="A と B の波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/encoder/#turn)

## バタつきは、打ち消し合う

中身は金属の接点なので、触れた瞬間に細かく震えます。A が 0 から 1 になった回数だけを数えると、震えた分も数えてしまいます。PIO の表は、行った分を戻った分で引くので、正しい数が残ります。

<img src="img/3_noise.webp" alt="震えを含む A と B の波形、A の立ち上がりを数える、PIO の表で数える" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/encoder/#noise)

## 16 行の表へ、飛び込む

入門編の論理回路と、同じ考え方です。前の A・B と今の A・B を並べると、0 から 15 の番地になります。

- <b>1. 並べて、飛ぶ</b> `in y, 2` と `in pins, 2` で 4 ビットを作り、`mov pc, isr` でその番地へ飛びます。
- <b>2. 増やすか、減らす</b> PIO には、足し算の命令がありません。反転して 1 減らし、もう一度反転すると、1 増えます。
- <b>3. 見える所に置く</b> `mov rxfifo[0], isr` で、最新の数を CPU から見える所へ置きます。RP2350 で加わった命令です。

### 1 回りは、長くても 73 ナノ秒

人の手はもちろん、モーターに付ける細かいエンコーダにも、余裕で追いつきます。CPU は好きなときに読むだけで、割り込みも要りません。

## 配線

抵抗もコンデンサも使わず、つまみを直接つなぎます。線を 1 に保つのは、ボードの中のプルアップです。

<img src="img/4_wire.webp" alt="エンコーダの A を GP14、B を GP15、C を GND へ。押しボタンの D を GP23、E を GND へつなぐ" width="760">

### 逆に回るときは

右に回して数が減るなら、A と B を入れ替えます。部品によって、呼び方が逆のことがあります。

### 線が長いときは

つまみが 10 cm より遠いなら、A と B をそれぞれ 10 kΩ で 3.3 V につなぎます。中のプルアップは弱く、雑音を拾いやすいためです。

## プログラム

回した目盛りの数を、UART（GP0）に表示します。CPU はわざと 0.5 秒ずつ寝ていますが、その間に回した分も、数に入ります。軸を押すと 0 に戻ります。

### [encoder.pio](encoder.pio)

```asm
; 番地 0〜15 は、前の A・B と今の A・B を並べた 4 ビット。どちらへ回ったかの表になっている
.program encoder
.fifo txput
.origin 0
    jmp same        ; 00 → 00
    jmp up          ; 00 → 01
    jmp down        ; 00 → 10
    jmp same        ; 00 → 11 (飛んだので数えない)
    jmp down        ; 01 → 00
    jmp same        ; 01 → 01
    jmp same        ; 01 → 10 (飛んだ)
    jmp up          ; 01 → 11
    jmp up          ; 10 → 00
    jmp same        ; 10 → 01 (飛んだ)
    jmp same        ; 10 → 10
    jmp down        ; 10 → 11
    jmp same        ; 11 → 00 (飛んだ)
    jmp down        ; 11 → 01
    jmp up          ; 11 → 10
    jmp same        ; 11 → 11
down:
    jmp x-- same    ; 1 減らす
.wrap_target
public same:
    mov isr, x
    mov rxfifo[0], isr  ; 今の数を、CPU がいつでも読める所に置く
    mov isr, null
    in y, 2         ; 前の A・B
    in pins, 2      ; 今の A・B
    mov y, isr      ; 次の回のために覚える
    mov pc, isr     ; 表の番地へ飛ぶ
up:
    mov x, ~x       ; 1 増やす命令はないので、反転して 1 減らし、また反転する
    jmp x-- up2
up2:
    mov x, ~x
.wrap
```

### [main.c](main.c)

```c
// ロータリーエンコーダを PIO で数える。CPU が 0.5 秒寝ていても、数え落とさない
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "encoder.pio.h"

#define PIN_AB    14        // GP14 が A、GP15 が B
#define PIN_PUSH  23        // 軸の押しボタン。押すと 0 に戻る
#define PER_CLICK 4         // カチッと 1 つ回すと、4 回変わる (1 周 20 目盛り、20 パルスなどの品)

static PIO pio = pio0;
static uint sm;

static void encoder_init(void) {
  sm = pio_claim_unused_sm(pio, true);
  pio_add_program(pio, &encoder_program);       // 表を使うので、必ず 0 番地から置く
  pio_sm_config c = encoder_program_get_default_config(0);
  sm_config_set_in_pins(&c, PIN_AB);
  sm_config_set_in_shift(&c, false, false, 32);
  for (uint p = PIN_AB; p < PIN_AB + 2; p++) {
    pio_gpio_init(pio, p);
    gpio_pull_up(p);
  }
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_AB, 2, false);
  sleep_ms(1);                                  // プルアップで線が 1 になるのを待つ
  pio_sm_init(pio, sm, encoder_offset_same, &c);
  pio_sm_exec(pio, sm, pio_encode_mov(pio_y, pio_pins));      // 今の A・B から始める
  pio_sm_exec(pio, sm, pio_encode_set(pio_x, 0));
  pio_sm_set_enabled(pio, sm, true);
}

// 今の数。待たずに、いつでも読める
static int32_t encoder_count(void) {
  return pio->rxf_putget[sm][0];
}

int main(void) {
  stdio_init_all();
  gpio_init(PIN_PUSH);
  gpio_pull_up(PIN_PUSH);
  encoder_init();
  int32_t zero = 0, last = -1;
  while (true) {
    int32_t n = encoder_count();
    if (!gpio_get(PIN_PUSH)) zero = n;
    int32_t click = (n - zero + PER_CLICK / 2) >> 2;          // 4 回の変化で 1 目盛り
    if (click != last) printf("%ld\n", (long)click);
    last = click;
    sleep_ms(500);                              // わざと寝る。その間も PIO が数えている
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(encoder C CXX ASM)
pico_sdk_init()

add_executable(encoder main.c)
pico_generate_pio_header(encoder ${CMAKE_CURRENT_LIST_DIR}/encoder.pio)
target_link_libraries(encoder pico_stdlib hardware_pio hardware_clocks)
pico_add_extra_outputs(encoder)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/encoder -B build/encoder -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/encoder
```

`build/encoder/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、向きと数、接点の震え、追いつける速さを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>1 目盛りで進む数は、部品で違います。</b> 4 段のほかに、2 段の品もあります。数が半分しか進まないときは、`PER_CLICK` と割る数を変えます。
- <b>2 本が同時に変わったときは、数えません。</b> どちらへ回ったか、決められないからです。1 回り 73 ナノ秒なので、手で回す限り起こりません。
- <b>表は、必ず 0 番地から置きます。</b> 飛び先が 0〜15 番地と決まっているためです。同じ PIO に、論理回路の回の表と一緒には置けません。
- <b>4 個まで、同じ命令で動きます。</b> 命令はステートマシン 4 個で共有できます。つまみを 4 つに増やしても、命令は 27 個のままです。

---

[サンプルの一覧へ戻る](../../README.md)
