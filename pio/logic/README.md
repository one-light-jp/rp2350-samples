# PIO で論理回路を作る

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/logic/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="スイッチ A と B が RP2350Bボードの GP16 と GP17 に、LED が GP32 につながっている絵。右上の画面に AND の真理値表があり、両方のスイッチが入ると LED が光る" width="420">

AND や OR は、デジタル回路のいちばん小さな部品です。RP2350 の PIO なら、たった 4 命令で作れます。

命令の並びが、そのまま真理値表になります。書き換えれば、別の回路に変わります。

絵はイメージです。GND の配線と、LED の抵抗は省いています。

## さわってみる

命令の一覧で色が付いた行が、いま実行している番地です。ホームページ版では、スイッチを押すと LED が変わり、`side` の 0 と 1 も変えられます。

<img src="img/2_try.webp" alt="回路を選ぶ、0 番地の side を反転。今は 0、1 番地の side を反転。今は 0、2 番地の side を反転。今は 0、3 番地の side を反転。今は 1" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/logic/#try)

## 入力の値が、次の番地になる

PIO には、ピンの値を「次に実行する番地」にする命令があります。入力 A と B の 2 本を読むと、値は 0 から 3 になり、4 つの番地のどれかへ飛びます。

- <b>1. ピンを読む</b> A=1、B=1 なら値は 3 です。A が 1 の位、B が 2 の位になります。
- <b>2. その番地へ飛ぶ</b> `mov pc, pins` で、3 番地へ飛びます。
- <b>3. 答えを出す</b> 3 番地の `side 1` が、出力を 1 にします。同時に、次の入力を読みます。

### FPGA の中身と同じ考え方

入力で表を引き、書いてある答えを出す。この小さな表は LUT と呼ばれ、FPGA はこれを何千個も並べて回路を作ります。PIO の 1 ブロックは 32 命令なので、入力 5 本までの表を 1 つ作れます。

同じ表なら、ステートマシン 4 個で共有できます。AND を 4 つ並べても、命令は 4 つのままです。

## 足し算と、記憶

表を少し大きくするだけで、コンピューターの基本になる 2 つの回路ができます。

### 足し算をする（半加算器）

出力を 2 本にして、答えを 2 進数で書きます。1 + 1 は、2 の位が 1 で 1 の位が 0 です。

<img src="img/3_more.webp" alt="「足し算と、記憶」の図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/logic/#more)

### 覚える（ラッチ）

今の出力 Q も入力に加えます。SET を離しても、Q=1 の番地にとどまるので、押したことを覚えています。

<img src="img/4_more.webp" alt="「足し算と、記憶」の図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/logic/#more)

## 答えが出るまで、約 0.00000003 秒

上で選んだ回路の波形です。入力が変わってから出力が変わるまでは、3 から 4 サイクル。150 MHz なら 20〜27 ナノ秒（ns）で、ピンの出入りの分がわずかに加わります。

<img src="img/5_time.webp" alt="入力 A、B と出力の波形、入力が変わってから 3 から 4 サイクルあとに出力が変わる波形" width="760">

### CPU は何もしない

CPU が別の計算で忙しくても、割り込みが入っても、この速さは変わりません。3 つの PIO に別々の回路を入れて、同時に動かせます。

### 専用の IC よりは遅い

74HC シリーズの AND は、10 ns ほどで答えます。PIO は少し遅い代わりに、書き換えるだけで別の回路になり、部品も増えません。

## 配線

3 つの回路を同時に試せる配線です。1 つだけ試すなら、その段だけつなぎます。

<img src="img/6_wire.webp" alt="ボタンを GP16、GP17、GP18、GP19、GP22、GP23 と GND の間につなぎ、LED を 1 kΩ を通して GP32、GP33、GP34、GP24 と GND の間につなぐ" width="760">

### ボタンに抵抗は要らない

ボタンは GND との間につなぎます。押していないときは、内蔵のプルアップで 3.3 V になります。押すと 1 に見えるように、入力を反転する設定にしています。

### LED には抵抗を入れる

1 kΩ を直列に入れます。LED の長い足を抵抗の側、短い足を GND の側にします。ボードの電源は 3.3 V です（[最小の配線](https://www.one-light.jp/product/rp2350b/#start)）。

## プログラム

### [logic.pio](logic.pio)

```asm
; 入力の値が、次に実行する番地になる。その番地の side が、答えになる
; つまり、side の列が真理値表。書き換えると別の回路になる

.program and_gate               ; 入力 A, B → 出力 1 本
.side_set 1
.origin 0
    mov pc, pins    side 0      ; 0 番地: A=0 B=0
    mov pc, pins    side 0      ; 1 番地: A=1 B=0
    mov pc, pins    side 0      ; 2 番地: A=0 B=1
    mov pc, pins    side 1      ; 3 番地: A=1 B=1

.program half_adder             ; 入力 A, B → 1 の位、2 の位
.side_set 2
.origin 0
    mov pc, pins    side 0b00   ; 0 + 0 = 0
    mov pc, pins    side 0b01   ; 1 + 0 = 1
    mov pc, pins    side 0b01   ; 0 + 1 = 1
    mov pc, pins    side 0b10   ; 1 + 1 = 2

.program latch                  ; 入力 SET, RESET と、今の出力 Q → 次の Q
.side_set 1
.origin 0
    mov pc, pins    side 0      ; Q=0 のまま
    mov pc, pins    side 1      ; SET で 1 にする
    mov pc, pins    side 0      ; RESET で 0 にする
    mov pc, pins    side 0      ; 両方なら RESET が勝つ
    mov pc, pins    side 1      ; Q=1 のまま
    mov pc, pins    side 1      ; SET
    mov pc, pins    side 0      ; RESET
    mov pc, pins    side 0      ; 両方
```

### [main.c](main.c)

```c
// PIO で作る論理回路。3 つの PIO に 1 つずつ入れて、同時に動かす
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "logic.pio.h"

// 入力は in から nin 本、出力は out から nout 本 (どちらも続きのピン)
static void start(PIO pio, const pio_program_t *prog, pio_sm_config c,
                  uint in, uint nin, uint out, uint nout) {
  pio_set_gpio_base(pio, 16);               // GP16〜47 を使う
  pio_add_program(pio, prog);               // .origin 0 なので、必ず 0 番地から入る
  sm_config_set_in_pins(&c, in);
  sm_config_set_in_pin_count(&c, nin);      // この本数だけを読む (RP2350 の機能)
  sm_config_set_sideset_pins(&c, out);
  for (uint i = 0; i < nout; i++) pio_gpio_init(pio, out + i);
  pio_sm_set_consecutive_pindirs(pio, 0, out, nout, true);
  pio_sm_init(pio, 0, 0, &c);
  pio_sm_set_enabled(pio, 0, true);
}

// ボタンは GND との間につなぐ。押すと 1 に見えるように、入力を反転する
static void button(uint pin) {
  gpio_init(pin);
  gpio_pull_up(pin);
  gpio_set_inover(pin, GPIO_OVERRIDE_INVERT);
}

static void setup_logic(void) {
  const uint buttons[] = { 16, 17, 18, 19, 22, 23 };
  for (int i = 0; i < 6; i++) button(buttons[i]);

  start(pio0, &and_gate_program,   and_gate_program_get_default_config(0),   16, 2, 32, 1);
  start(pio1, &half_adder_program, half_adder_program_get_default_config(0), 18, 2, 33, 2);
  start(pio2, &latch_program,      latch_program_get_default_config(0),      22, 3, 24, 1);   // 自分の出力 GP24 も読む
}

// LED の代わりに 7 セグ (入門編 2 の配線) で見るとき: 桁 2 と、点をつけておく。Q は桁 1 の点に出る
static void use_7seg(void) {
  const uint on[] = { 25, 39 };
  for (int i = 0; i < 2; i++) {
    gpio_init(on[i]);
    gpio_set_dir(on[i], GPIO_OUT);
    gpio_put(on[i], 1);
  }
}

int main(void) {
  setup_logic();
  use_7seg();
  while (true) tight_loop_contents();       // あとは CPU は何もしない
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(logic C CXX ASM)
pico_sdk_init()

add_executable(logic main.c)
pico_generate_pio_header(logic ${CMAKE_CURRENT_LIST_DIR}/logic.pio)
target_link_libraries(logic pico_stdlib hardware_pio)
pico_add_extra_outputs(logic)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/logic -B build/logic -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/logic
```

`build/logic/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

OR を作るなら、`and_gate` の 1、2 番地を `side 1` に変えます。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、3 つの回路の答えと遅れを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>RP2350 用の書き方です。</b> 読む本数を絞る設定は RP2350 で加わりました。初代の RP2040 では、同じ命令が使えません。
- <b>表は、必ず 0 番地から置きます。</b> 入力の値がそのまま番地になるためです。1 つの PIO ブロックに入る表は、1 つだけです。
- <b>入力が同時に変わると、一瞬だけ違う答えが出ることがあります。</b> 2 本のわずかな時間差を、別の組み合わせとして読むためです。ふつうの論理回路でも起こります。
- <b>ラッチの入力は、27 ns より長く保ちます。</b> 短すぎると、Q が 0 と 1 を行き来し続けます。人が押すボタンなら問題ありません。

---

[サンプルの一覧へ戻る](../../README.md)
