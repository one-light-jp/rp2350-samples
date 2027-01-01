# PIO でモーターを回す

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/stepper/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの GP24 から GP27 の 4 本が、モーターを動かす基板につながり、その先のモーターが回っている絵。上にボタンがある" width="420">

ステッピングモーターは、コイルの電気を切り替えるたびに、決まった角度だけ動きます。何回切り替えたかを数えれば、どれだけ回ったかがわかります。

なめらかに回すこつは、切り替える間隔をそろえることです。PIO は、1 マイクロ秒の単位で間隔を守ります。

絵はイメージです。電源と GND の配線は省いています。モーターは、実物より速く描いています。

## 電気を切り替えると、一歩動く

真ん中の磁石は、電気の流れたコイルに引き寄せられます。流すコイルを 1 つずつ、となりへ移していくと、図の磁石は 4 歩で 1 周します。

<img src="img/2_step.webp" alt="4 つのコイルと、真ん中の磁石の図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/stepper/#step)

この図は、歩幅を大きく描いた模型です。28BYJ-48 の中の磁石はもっと細かく分かれていて、32 歩で 1 周します。その先に約 64 分の 1 のギアがあるので、軸が 1 回転するのは 32 × 64 = 2048 歩です。

## CPU が寄り道すると、間隔が乱れる

CPU が時計を見ながら 1 歩ずつ切り替えると、ほかの仕事が入ったときに遅れます。遅れを取り戻そうとすると、今度は次の一歩が早すぎます。1 秒に 450 歩で回すときを比べます。

<img src="img/3_late.webp" alt="CPU が切り替える、CPU が切り替えるときの一歩ごとの時刻、PIO が切り替える、PIO が切り替えるときの一歩ごとの時刻" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/stepper/#late)

## いきなり速くは、回れない

止まっている磁石には重さがあるので、最初から速く切り替えると、付いていけません。ゆっくり歩き出して、少しずつ速くします。

<img src="img/4_ramp.webp" alt="いきなり回す、加速して回す" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/stepper/#ramp)

判定は、28BYJ-48 のデータシートにある「何も付けないときの速さ」（動き出しは 600、回り続けるのは 1000。1 組と 2 組を交互に流すときの歩数）を、半分にした目安です。重い物を付けると、もっと遅くなります。

## 1 歩を、1 つの数にする

CPU は、これから歩く分を全部、表にします。1 歩が 32 ビットの数 1 つです。

- <b>1. コイルの形を出す</b> 数の下 4 ビットを `out pins, 4` で 4 本の線に出します。
- <b>2. 待つ</b> 残りの 28 ビットは、待つ時間です。1 命令を 1 マイクロ秒にしてあるので、長さは 1 マイクロ秒の単位で決められます。
- <b>3. 次をもらう</b> DMA が次の数を届けます。加速も減速も、数の並びに入っています。

### CPU が止まっても、最後まで回る

1 回転分の表は約 8 KB です。DMA に渡したあとは、CPU が別の計算をしていても、間隔は変わりません。最後の 1 語でコイルの電気を切るので、熱くなりにくくしています。

## 配線

28BYJ-48 は、ULN2003 の基板とセットで売られていることが多いモーターです。マイコンのピンではコイルを動かせないので、必ずこの基板を通します。

<img src="img/5_wire.webp" alt="GP24 から GP27 を ULN2003 の基板の IN1 から IN4 へ。基板のプラスに外部の 5 V、マイナスに GND。モーターは 5 本のコネクタで基板につなぐ。ボタンは GP16 と GND の間" width="760">

### 5 V は、別に用意する

この例では、いつも 1 組だけに流します。電流は、50 Ω の品で約 0.1 A、22 Ω の品で約 0.2 A です。ボードの 3.3 V からは取らず、5 V の電源を基板につなぎます。GND は、ボードと必ずつないでください。

### 震えるだけで回らないとき

IN1〜IN4 の順番を確かめます。1 本でも入れ替わると、行ったり来たりします。逆に回るだけなら、4 本を逆の順につなぎ替えれば、正しい向きに回ります。

## プログラム

ボタンを押すと、1 秒に 100 歩から歩き出し、450 歩まで加速して 1 回転し、減速して止まります。次に押すと、逆に回ります。1 回転は約 5.2 秒です。

### [stepper.pio](stepper.pio)

```asm
; 1 ワード = 4 つのコイルの形 (4 ビット) と、次の一歩までの時間 (28 ビット)
; 1 命令 = 1 マイクロ秒で動かす
.program stepper
.wrap_target
    out pins, 4         ; コイルの形を出す
    out x, 28           ; 待つ長さ
rest:
    jmp x-- rest        ; x + 1 マイクロ秒待つ
.wrap
```

### [main.c](main.c)

```c
// ステッピングモーター (28BYJ-48 と ULN2003 の基板) を PIO と DMA で回す
// ボタンを押すと、加速して 1 回転し、減速して止まる。次に押すと逆に回る
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "stepper.pio.h"

#define PIN_COIL   24       // GP24〜27 が IN1〜IN4
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define TURN       2048     // 1 回転の歩数 (磁石が 32 歩で 1 周、ギアが約 64 分の 1)
#define V_START    100      // 歩き出しの速さ (1 秒の歩数)
#define V_TOP      450      // 一番速いとき
#define ACCEL      500      // 1 秒で増やす速さ
#define HOLD_US    100000   // 着いてから、コイルの電流を切るまで

static const uint8_t coil[4] = { 1, 2, 4, 8 };   // 電気を流すのは、いつも 1 つ
static uint32_t move[TURN + 1];
static PIO pio = pio0;
static uint sm;
static int dma;
static uint now;            // 今、coil の何番目か

static void stepper_init(void) {
  sm = pio_claim_unused_sm(pio, true);
  uint off = pio_add_program(pio, &stepper_program);
  pio_sm_config c = stepper_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_COIL, 4);
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 1e6f);       // 1 命令 = 1 マイクロ秒
  for (uint p = PIN_COIL; p < PIN_COIL + 4; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_COIL, 4, true);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);

  dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma, &d, &pio->txf[sm], NULL, 0, false);
}

// n 歩目の次まで何マイクロ秒待つか。端から離れるほど速くし、V_TOP で頭打ちにする
static uint32_t interval(uint n, uint steps) {
  uint edge = n < steps - 1 - n ? n : steps - 1 - n;
  uint32_t v2 = V_START * V_START + 2 * ACCEL * edge;
  if (v2 > V_TOP * V_TOP) v2 = V_TOP * V_TOP;
  return (uint32_t)(1e6f / sqrtf((float)v2));
}

// 動きを全部表にしてから、DMA に渡す。渡したら CPU の仕事は終わり
static void stepper_move(uint steps, int dir) {
  for (uint n = 0; n < steps; n++) {
    now = (now + dir) & 3;
    uint32_t us = n == steps - 1 ? HOLD_US : interval(n, steps);
    move[n] = coil[now] | (us - 3) << 4;        // 1 歩に、待つ以外の 3 命令がかかる
  }
  move[steps] = 0;                              // コイルを全部切る。発熱を防ぐ
  dma_channel_transfer_from_buffer_now(dma, move, steps + 1);
}

int main(void) {
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  stepper_init();
  int dir = 1;
  while (true) {
    if (!gpio_get(PIN_BUTTON) && !dma_channel_is_busy(dma) && pio_sm_is_tx_fifo_empty(pio, sm)) {
      stepper_move(TURN, dir);
      dir = -dir;
    }
    sleep_ms(20);
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(stepper C CXX ASM)
pico_sdk_init()

add_executable(stepper main.c)
pico_generate_pio_header(stepper ${CMAKE_CURRENT_LIST_DIR}/stepper.pio)
target_link_libraries(stepper pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(stepper)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/stepper -B build/stepper -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/stepper
```

`build/stepper/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、コイルを切り替える順番と間隔、加速と減速、最後に電気を切ることを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>回った量は、数えているだけです。</b> 重すぎて付いていけなくても、プログラムは気づきません。位置が大事な機械では、端に付けたスイッチなどで、ときどき基準に戻します。
- <b>止まっている間は、力が抜けています。</b> コイルの電気を切るからです。止まったまま支えたいときは、最後の 0 を送らないようにします。その間は電流が流れ続け、モーターは熱くなります。
- <b>2 組に流すと、力は増えますが、電流も 2 倍です。</b> 1 組と 2 組を交互に流すと、1 歩が半分になり、動きがなめらかになります。電源に余裕があるときは、`coil` を `{ 1, 3, 2, 6, 4, 12, 8, 9 }` の 8 個にし、`& 3` を `& 7` に、`TURN` と 3 つの速さを 2 倍にします。
- <b>抵抗の値は、品によって違います。</b> 28BYJ-48 には、コイルが 50 Ω の物と、約 22 Ω の物があります。22 Ω だと電流は 2 倍以上になるので、電源の余裕を確かめてください。12 V 用の品もあります。
- <b>3 相のブラシレスモーターは、動かし方が違います。</b> 上下の部品が同時に入らないように、すき間を空ける必要があります。この回の回路では動きません。

---

[サンプルの一覧へ戻る](../../README.md)
