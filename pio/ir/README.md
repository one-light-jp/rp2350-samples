# PIO でリモコンを作る

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/ir/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの左側の GP12 につながる赤外線 LED から光が出て、白い壁で跳ね返り、GP13 につながる受光モジュールに届く絵" width="420">

テレビのリモコンは、目に見えない赤外線をチカチカさせて、番号を送っています。PIO なら、送る側も受ける側も、CPU をほとんど使わずに作れます。

送った光は白い紙や壁で跳ね返るので、ボード 1 枚で両方を試せます。

絵はイメージです。抵抗、トランジスタ、ボタン、電源の配線は省いています。

## ボタン 1 つで、32 ビット

リモコンのボタンを押すと、「リモコンの番号」と「命令の番号」を送ります。どちらも、0 と 1 をひっくり返した値を続けて送り、受けた側が見比べます。ホームページ版では、四角を押して、そのビットを途中で壊せます。

<img src="img/2_send.webp" alt="命令のボタン、送る光の波形、1 番目のビット、1、2 番目のビット、0、3 番目のビット、1、4 番目のビット、0、5 番目のビット、1、6 番目のビット、1、7 番目のビット、0、8 番目のビット、0、9 番目のビット、0、10 番目のビット、1、11 番目のビット、0、12 番目のビット、1、13 番目のビット、0、14 番目のビット、0、15 番目のビット、1、16 番目のビット、1、17 番目のビット、0、18 番目のビット、0、19 番目のビット、0、20 番目のビット、0、21 番目のビット、0、22 番目のビット、0、23 番目のビット、0、24 番目のビット、0、25 番目のビット、1、26 番目のビット、1、27 番目のビット、1、28 番目のビット、1、29 番目のビット、1、30 番目のビット、1、31 番目のビット、1、32 番目のビット、1" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/ir/#send)

## 点滅させるのは、太陽に負けないため

赤外線は、太陽や照明からも出ています。そこで、送る光を 1 秒に 3 万 8 千回点滅させます。受ける部品は、その速さで点滅する光だけを拾います。

<img src="img/3_blink.webp" alt="光の出し方、届く光と、受ける部品の出力" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/ir/#blink)

## 回数で送り、長さで受ける

送る PIO と受ける PIO は、別々のステートマシンで同時に動きます。

- <b>1. 送る</b> CPU が渡すのは「何回点滅し、何回分休むか」です。PIO は 12 命令で 1 回の点滅を作り、その回数だけくり返します。
- <b>2. 受ける</b> 線が 0 になってから、次に 0 になるまでの長さを、10 マイクロ秒ずつ数えます。CPU に渡すのは、その数だけです。
- <b>3. 読み解く</b> 短ければ 0、長ければ 1。32 個そろったら、ひっくり返した値と見比べて、正しければ採用します。

### 押し続けたときは、短い合図だけ

音量のボタンを押し続けると、同じ命令を何度も送る代わりに、「まだ押しています」という短い合図を 110 ミリ秒ごとに送ります。電池を長持ちさせる工夫です。

## 配線

赤外線 LED には約 50 mA を流すので、トランジスタを使います。受ける側は、38 kHz 用の受光モジュールをつなぐだけです。

<img src="img/4_wire.webp" alt="GP12 から 1 キロオームを通して NPN トランジスタのベースへ。3.3 V から 33 オームと赤外線 LED を通してコレクタへ。受光モジュールの 1 番 OUT を GP13、2 番を GND、3 番を 100 オームを通して 3.3 V へつなぎ、3 番と GND の間に 0.1 マイクロファラドのコンデンサを入れる。ボタンは GP16 から GP23" width="760">

### 向きは、同じほうへ

LED と受ける部品を並べて、同じほうへ向けます。10〜30 cm 先に白い紙を置くと、跳ね返った光が届きます。

### スマートフォンで見える

赤外線は目に見えませんが、スマートフォンのカメラには、うすい紫に写ることがあります。光っているかを確かめるのに便利です。

## プログラム

ボタンを押すと、命令 0〜7 を送ります。受け取った番号は、UART（GP0）に表示します。家にあるリモコンを向けると、NEC 方式の物なら、その番号も読めます。

### [ir.pio](ir.pio)

```asm
; 送る: 1 語 = 光らせる回数 (下の 16 ビット) + 休む回数 (上の 16 ビット)。1 回は 38 kHz の 1 周期
.program ir_tx
.side_set 1
.wrap_target
    out x, 16       side 0
mark:
    nop             side 1 [3]  ; 12 分の 4 だけ光る
    jmp x-- mark    side 0 [7]  ; 残りは消す
    out x, 16       side 0
space:
    jmp x-- space   side 0 [11] ; 光らせずに、1 周期ずつ休む
.wrap

; 受ける: 線が 0 になってから、次に 0 になるまでの長さを測る。1 = 10 マイクロ秒
.program ir_rx
.wrap_target
    mov x, ~null
low:
    jmp x-- low2    ; 0 の間、数える
low2:
    jmp pin high
    jmp low
high:
    jmp x-- high2 [1] ; 1 の間も、同じ速さで数える
high2:
    jmp pin high
    mov isr, ~x
    push noblock
.wrap
```

### [main.c](main.c)

```c
// 赤外線リモコン (NEC 方式) を、送って、受ける
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "ir.pio.h"

#define PIN_TX   12         // 赤外線 LED のトランジスタへ
#define PIN_RX   13         // 受光モジュールの OUT
#define PIN_KEY  16         // GP16〜23 がボタン。命令 0〜7 を送る
#define KEYS     8
#define ADDRESS  0x35       // このリモコンの番号。家の機器と重ならない値にする

static PIO pio = pio0;
static uint tx, rx;

// ---- 送る ----
static uint32_t queue[40];
static int put, taken;

static void ir_put(uint mark, uint space) {     // 38 kHz の回数で指定する
  queue[put++] = (space - 1) << 16 | (mark - 1);
}

// PIO に空きがある分だけ渡す。待たないので、その間も受信できる
static void ir_pump(void) {
  while (taken < put && !pio_sm_is_tx_fifo_full(pio, tx)) pio_sm_put(pio, tx, queue[taken++]);
  if (taken == put) taken = put = 0;
}

static void ir_send(uint8_t address, uint8_t command) {
  uint32_t bits = address | (uint8_t)~address << 8 | command << 16 | (uint32_t)(uint8_t)~command << 24;
  ir_put(342, 171);                             // 始まり: 9 ミリ秒光らせ、4.5 ミリ秒休む
  for (int i = 0; i < 32; i++) ir_put(21, bits >> i & 1 ? 64 : 21);       // 休みが長ければ 1
  ir_put(21, 21);                               // 終わり
}

static void ir_send_repeat(void) {              // 押し続けている間は、短い合図だけを送る
  ir_put(342, 86);
  ir_put(21, 21);
}

// ---- 受ける ----
typedef enum { IR_NONE, IR_PRESS, IR_REPEAT } ir_event_t;

// 長さ 1 つ (10 マイクロ秒単位) を渡す。1 回分がそろったら IR_PRESS を返す
static ir_event_t ir_feed(uint32_t w, uint8_t *address, uint8_t *command) {
  static uint32_t bits;
  static int n = -1;                            // -1 = 始まりを待っている
  if (w > 1250 && w < 1450) { n = 0; bits = 0; return IR_NONE; }          // 13.5 ミリ秒 = 始まり
  if (w > 1050 && w < 1200) { n = -1; return IR_REPEAT; }                 // 11.25 ミリ秒 = 押し続け
  if (n < 0) return IR_NONE;
  bool one = w > 190 && w < 260, zero = w > 80 && w < 145;                // 2.25 か 1.125 ミリ秒
  if (!one && !zero) { n = -1; return IR_NONE; }
  bits |= (uint32_t)one << n;
  if (++n < 32) return IR_NONE;
  n = -1;
  *address = bits;
  *command = bits >> 16;
  bool ok = (uint8_t)(bits >> 8) == (uint8_t)~*address && bits >> 24 == (uint8_t)~*command;
  return ok ? IR_PRESS : IR_NONE;               // 反転した値と合わなければ捨てる
}

static void ir_init(void) {
  tx = pio_claim_unused_sm(pio, true);
  uint off = pio_add_program(pio, &ir_tx_program);
  pio_sm_config c = ir_tx_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_TX);
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / (38000.0f * 12));      // 12 命令で 1 周期
  pio_gpio_init(pio, PIN_TX);
  pio_sm_set_consecutive_pindirs(pio, tx, PIN_TX, 1, true);
  pio_sm_init(pio, tx, off, &c);
  pio_sm_set_enabled(pio, tx, true);

  rx = pio_claim_unused_sm(pio, true);
  off = pio_add_program(pio, &ir_rx_program);
  c = ir_rx_program_get_default_config(off);
  sm_config_set_jmp_pin(&c, PIN_RX);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 300e3f);   // 3 命令で 10 マイクロ秒
  pio_gpio_init(pio, PIN_RX);
  gpio_pull_up(PIN_RX);
  pio_sm_set_consecutive_pindirs(pio, rx, PIN_RX, 1, false);
  pio_sm_init(pio, rx, off, &c);
  pio_sm_set_enabled(pio, rx, true);
}

int main(void) {
  stdio_init_all();
  for (uint p = PIN_KEY; p < PIN_KEY + KEYS; p++) {
    gpio_init(p);
    gpio_pull_up(p);
  }
  ir_init();
  int held = -1;
  uint64_t next = 0;
  while (true) {
    int key = -1;
    for (int k = 0; k < KEYS; k++) if (!gpio_get(PIN_KEY + k)) key = k;
    uint64_t now = time_us_64();
    if (now >= next && key >= 0 && !put) {
      if (key != held) ir_send(ADDRESS, key);
      else ir_send_repeat();
      next = now + 110000;                      // 次は 110 ミリ秒あと
      held = key;
    }
    if (key < 0) held = -1;
    ir_pump();

    uint8_t address, command;
    while (!pio_sm_is_rx_fifo_empty(pio, rx)) {
      ir_event_t e = ir_feed(pio_sm_get(pio, rx), &address, &command);
      if (e == IR_PRESS) printf("address %02x  command %02x\n", address, command);
      if (e == IR_REPEAT) printf("repeat\n");
    }
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(ir C CXX ASM)
pico_sdk_init()

add_executable(ir main.c)
pico_generate_pio_header(ir ${CMAKE_CURRENT_LIST_DIR}/ir.pio)
target_link_libraries(ir pico_stdlib hardware_pio hardware_clocks)
pico_add_extra_outputs(ir)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/ir -B build/ir -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/ir
```

`build/ir/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、点滅の速さ、送った番号を受け取れること、長さが揺れた信号、壊れた信号を捨てることを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>家の機器が動くことがあります。</b> リモコンの番号が同じ機器は、反応します。サンプルの番号 0x35 で何かが動いたら、別の値に変えてください。
- <b>読めないリモコンもあります。</b> 日本では、NEC 方式のほかに「家製協（AEHA）方式」と「ソニー方式」がよく使われます。このサンプルが読むのは、8 ビットの番号を使う NEC 方式だけです。
- <b>赤外線 LED を、近くでのぞき込まないでください。</b> 見えない光なので、まぶしいと感じません。電流も、これ以上は増やさないようにします。
- <b>受ける部品の足の並びは、品によって違います。</b> 図は TSOP38238 の並びです。逆につなぐと壊れることがあるので、データシートで確かめてください。

---

[サンプルの一覧へ戻る](../../README.md)
