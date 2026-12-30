# PIO で音を鳴らす

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/i2s/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードから 3 本の線が小さなアンプにつながり、スピーカーから音が出ている絵。左には 8 つの鍵盤があり、ボードの 8 本のピンにつながっている" width="420">

I2S は、音を数字のまま送るための 3 本の線です。RP2350 に I2S の専用回路はありませんが、PIO なら 8 命令で作れます。

小さなアンプとスピーカー、ボタン 8 個をつなぐと、電子ピアノになります。

絵はイメージです。電源と GND の配線は省いています。

## 鳴らしてみる

ホームページ版では、鍵盤を押すと、サンプルプログラムと同じ形の波が出ます。「音を出す」を押すと、音も聞けます。

<img src="img/2_try.webp" alt="1 つの音を表すビット数、16 ビットで表した波の形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/i2s/#try)

## 音は、1 秒に 4 万 8 千個の数字

スピーカーの動きを、とても短い間隔で数字にします。1 つの数字は 16 ビット、つまり 65,536 段階です。I2S は、その数字を左右 2 つ分ずつ、休みなく送ります。

- <b>BCLK（ビットの合図）</b> 1 回上がるごとに、アンプがデータを 1 ビット読みます。1 秒に約 154 万回です。
- <b>LRC（左右の合図）</b> 0 なら左、1 なら右の音です。1 秒に 4 万 8 千回くり返します。
- <b>DATA（音の数字）</b> 大きい桁から順に、1 ビットずつ送ります。

### PIO が向いている理由

音は、送る間隔がずれると雑音になります。CPU がピンを動かすと、割り込みのたびに間隔が乱れます。PIO は CPU と関係なく、同じ間隔で送り続けます。

使うのは、ステートマシン 1 個と 8 命令だけです。残りは、これまでの特集の回路に使えます。

## 3 本の線を、ゆっくり見る

白い線が今の時刻で、下の表で色が付いた行が、実行中の命令です。ホームページ版では、波の高さを変えると、DATA の 0 と 1 が変わります。

<img src="img/3_wave.webp" alt="BCLK、LRC、DATA の波形、左右の切り替えは、1 ビット早い" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/i2s/#wave)

## 音が途切れないしくみ

音を入れる箱（バッファー）を 2 つ用意します。DMA が片方を送っている 5.3 ミリ秒の間に、CPU がもう片方へ次の音を入れます。送り終わると、DMA は自動で相手の箱に替わります。

<img src="img/4_gap.webp" alt="CPU の様子、2 つのバッファーを使う順番の図、CPU がいつも先に音を入れ終えている" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/i2s/#gap)

## 配線

アンプは MAX98357A のモジュールです。I2S を受けて、スピーカーを直接鳴らします。設定も、ほかのクロックも要りません。

<img src="img/5_wire.webp" alt="8 つのボタンを GP16 から GP23 と GND の間につなぐ。GP28 を BCLK、GP29 を LRC、GP30 を DIN、GND を GND へつなぎ、アンプの VIN に 5 V を入れる。スピーカーは OUT+ と OUT− につなぐ" width="760">

### アンプの電源は 5 V

ボードの 3.3 V とは別に、5 V を VIN に入れます。GND は共通です。アンプは 3.3 V でも動きますが、音は小さくなります。SD と GAIN は、つながなくてかまいません。

### スピーカーは 2 本ともアンプへ

4〜8 Ω のスピーカーを OUT+ と OUT− の間につなぎます。どちらも GND ではないので、GND にはつなぎません。ボタンは GND との間につなぎ、抵抗は要りません。

## プログラム

### [i2s.pio](i2s.pio)

```asm
; I2S で 16 ビットのステレオを送る。1 ビット = 2 サイクル
; pico-extras の audio_i2s.pio をもとに、コメントを日本語にした
; Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
; SPDX-License-Identifier: BSD-3-Clause

.program i2s_out
.side_set 2                         ; 左の桁 = LRC、右の桁 = BCLK

send_r:                             ; 右の音。LRC = 1
    out pins, 1         side 0b10   ; BCLK を下げて、次のビットを出す
    jmp x-- send_r      side 0b11   ; BCLK を上げる。アンプはここで読む
    out pins, 1         side 0b00   ; 最後の 1 ビットは、LRC を切り替えてから出す
    set x, 14           side 0b01
send_l:                             ; 左の音。LRC = 0
    out pins, 1         side 0b00
    jmp x-- send_l      side 0b01
    out pins, 1         side 0b10
public start:
    set x, 14           side 0b11
```

### [main.c](main.c)

```c
// 8 つのボタンで鳴らす電子ピアノ。音は I2S でアンプ (MAX98357A) へ送る
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "i2s.pio.h"

#define PIN_BCLK  28        // 次の GP29 が LRC
#define PIN_DATA  30
#define PIN_KEY   16        // GP16〜23 がド〜高いド
#define KEYS      8
#define RATE      48000     // 1 秒に送る音の数
#define FRAMES    256       // 1 つのバッファー = 5.3 ミリ秒
#define PEAK      3500      // 1 音の大きさ。8 音重ねても 32767 を超えない

// 1 語に右 16 ビットと左 16 ビット。DMA が先頭へ戻れるように、大きさにそろえて置く
static uint32_t buf[2][FRAMES] __attribute__((aligned(FRAMES * 4)));
static int dma[2];

static int16_t wave[1024];                      // 波 1 周期分
static struct { uint32_t pos, step; int32_t level; bool down, attack; } key[KEYS];

// ---- 音を作る ----
static void __not_in_flash_func(fill)(uint32_t *out) {
  for (int k = 0; k < KEYS; k++) {
    bool now = gpio_get(PIN_KEY + k);
    if (now && !key[k].down) key[k].attack = true;
    key[k].down = now;
  }
  for (int i = 0; i < FRAMES; i++) {
    int32_t sum = 0;
    for (int k = 0; k < KEYS; k++) {
      int32_t v = key[k].level;                 // 今の大きさ (0〜2^24)
      if (key[k].attack) {                      // 押した直後は、なめらかに大きく
        v += ((1 << 24) - v) >> 6;
        if (v > 16000000) key[k].attack = false;
      } else {                                  // あとは小さくなる。離すと早く消える
        v -= v >> (key[k].down ? 15 : 12);
      }
      key[k].level = v;
      key[k].pos += key[k].step;
      sum += wave[key[k].pos >> 22] * (v >> 10) >> 14;
    }
    out[i] = (uint32_t)sum << 16 | (sum & 0xffff);   // 左右に同じ音
  }
}

// 片方のバッファーを送り終わるたびに呼ばれる。その間は、もう片方が鳴っている
static void __not_in_flash_func(on_dma)(void) {
  for (int i = 0; i < 2; i++) {
    if (!dma_channel_get_irq0_status(dma[i])) continue;
    dma_channel_acknowledge_irq0(dma[i]);
    fill(buf[i]);
  }
}

// ---- 用意 ----
static void setup_i2s(void) {
  PIO pio = pio0;
  uint sm = 0;
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &i2s_out_program);
  pio_sm_config c = i2s_out_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DATA, 1);
  sm_config_set_sideset_pins(&c, PIN_BCLK);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (RATE * 32 * 2));
  for (uint p = PIN_BCLK; p <= PIN_DATA; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_BCLK, 3, true);
  pio_sm_init(pio, sm, off + i2s_out_offset_start, &c);

  // 2 つの DMA が交互に送る。終わると自動で相手に替わり、読む場所は先頭に戻る
  dma[0] = dma_claim_unused_channel(true);
  dma[1] = dma_claim_unused_channel(true);
  for (int i = 0; i < 2; i++) {
    dma_channel_config d = dma_channel_get_default_config(dma[i]);
    channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
    channel_config_set_ring(&d, false, 10);     // 2^10 = 1024 バイトで先頭へ
    channel_config_set_chain_to(&d, dma[1 - i]);
    dma_channel_configure(dma[i], &d, &pio->txf[sm], buf[i], FRAMES, false);
    dma_channel_set_irq0_enabled(dma[i], true);
  }
  irq_set_exclusive_handler(DMA_IRQ_0, on_dma);
  irq_set_enabled(DMA_IRQ_0, true);
  dma_channel_start(dma[0]);
  pio_sm_set_enabled(pio, sm, true);
}

static void setup_keys(void) {
  static const float hz[KEYS] = { 261.63f, 293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 493.88f, 523.25f };
  for (int i = 0; i < 1024; i++) {
    float t = 2 * (float)M_PI * i / 1024;
    wave[i] = (int16_t)(PEAK * (0.75f * sinf(t) + 0.25f * sinf(2 * t)));
  }
  for (int k = 0; k < KEYS; k++) {
    key[k].step = (uint32_t)(hz[k] * 4294967296.0f / RATE);
    gpio_init(PIN_KEY + k);
    gpio_pull_up(PIN_KEY + k);                  // ボタンは GND との間につなぐ
    gpio_set_inover(PIN_KEY + k, GPIO_OVERRIDE_INVERT);   // 押すと 1 に見える
  }
}

int main(void) {
  setup_keys();
  setup_i2s();
  while (true) tight_loop_contents();           // 音は割り込みと DMA と PIO が続ける
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(piano C CXX ASM)
pico_sdk_init()

add_executable(piano main.c)
pico_generate_pio_header(piano ${CMAKE_CURRENT_LIST_DIR}/i2s.pio)
target_link_libraries(piano pico_stdlib hardware_pio hardware_dma hardware_irq hardware_clocks)
pico_add_extra_outputs(piano)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/i2s -B build/i2s -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/i2s
```

`build/i2s/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、8 つの音の高さと、I2S の信号の並びを確かめています。</b> 実機で鳴らした音は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>最初は、小さな音で試します。</b> `PEAK` の値を小さくすると、音が小さくなります。スピーカーに耳を近づけて試さないでください。
- <b>イヤホンや、ほかのアンプの入力にはつなぎません。</b> このアンプの出力は、スピーカー専用です。
- <b>48 kHz は、150 MHz からちょうど作れます。</b> 150 MHz ÷ 48 kHz は 3,125 で割り切れるため、LRC は揺れません。BCLK は 1 サイクル（6.7 ns）だけ揺れます。計算では実効値 1.9 ns で、アンプの許容値 12 ns より小さい値です。
- <b>44.1 kHz は割り切れません。</b> 平均の速さは合いますが、LRC もわずかに揺れます。

### 波形を実際に見るなら

ワンライトの [OL-SCOPE](https://www.one-light.jp/product/olscope/)（発売準備中）は、ブラウザで使うオシロスコープ兼ロジックアナライザです。I2S の 3 本の線を同時に見て、音の値に読み解けます。

---

[サンプルの一覧へ戻る](../../README.md)
