# PIO で声を録る

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/pdm/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="マイクに入った音が 0 と 1 の列になって RP2350Bボードに届き、画面でなめらかな波に変わる絵。ボタンを離すと、アンプとスピーカーから再生される" width="420">

デジタルマイクから出てくるのは、0 か 1 だけです。それが、1 秒に約 307 万個。平均すると、なめらかな声の波になります。

たくさん測って細かさを得る、「オーバーサンプリング」という方法です。PIO は 2 命令で取り込みます。

絵はイメージです。電源と GND の配線は省いています。

## 0 と 1 から、波へ

桃色が、マイクから出る 0 と 1 の列です。黄色は、それを平均した音です。倍率は、1 つの音を何個のビットから作るかを表します。ホームページ版では、倍率を変えて比べられます。

<img src="img/2_try.webp" alt="0 と 1 の決め方、8 倍のときの 0 と 1 の列と、平均した音の波" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/pdm/#try)

## 誤差を、次のビットで取り返す

1 ビットでは、波の高さを正しく表せません。そこでマイクは、出しすぎた分や足りない分を覚えておき、次のビットで埋め合わせます。この方法を ΔΣ（デルタシグマ）と呼びます。

- <b>1. マイクが 0 と 1 にする</b> 音が高いときは 1 が多く、低いときは 0 が多くなります。誤差は、耳に聞こえない高い音へ追いやられます。
- <b>2. PIO が取り込む</b> 3.072 MHz のクロックを出し、1 回に 1 ビットずつ読みます。DMA がメモリーに運びます。
- <b>3. CPU が平均する</b> 中央を重くした 1,024 ビットの平均で、高い音だけを消します。64 ビット進むごとに、16 ビットの音が 1 つできます。

### 64 倍で、どれだけ良くなるか

|  |  |
|---|---|
| 別々に決めて平均 | 雑音は、音の約 4 分の 1。4 倍多く測って、ようやく雑音が半分（1 ビット分）になります。 |
| ΔΣ で平均 | 雑音は、音の約 5,100 分の 1。倍率を 2 倍にするたびに、雑音が約 5 分の 1 になります。 |

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/pdm/)の計算式で求めた値です。本物のマイクでは、マイク自身の雑音のほうが大きくなります。

## 1 本の線に、マイク 2 個

マイクは、クロックが変わってから最大 105 ナノ秒（ns）で次のビットを出します。PIO は、次にクロックが変わる直前に読みます。灰色は、値が定まらない時間です。

<img src="img/3_wave.webp" alt="マイクの数、CLK と DATA の波形と、読む瞬間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/pdm/#wave)

## 配線

アンプの 3 本は、[I2S の回](https://www.one-light.jp/product/rp2350b/pio/i2s/#wire)と同じです。そこに、マイクの 2 本とボタン 1 個を追加します。

<img src="img/4_wire.webp" alt="マイクの 3V を 34 番 3V3 へ、CLK を 42 番 GP31 へ、DAT を 56 番 GP45 へ、GND と SEL を GND へつなぐ。録音ボタンは 19 番 GP16 と GND の間。アンプは GP28 を BCLK、GP29 を LRC、GP30 を DIN へ、VIN に 5 V を入れる" width="760">

### マイクの選び方

「PDM 出力」のデジタルマイクで、3.072 MHz のクロックと 3.3 V に対応する物を選びます。たとえば MP34DT01-M は、1〜3.25 MHz、1.64〜3.6 V です。SEL は、左右を決める端子です。

### マイクの穴をふさがない

小さな金属の箱に開いた穴が、音の入り口です。はんだの煙や、洗浄液が入らないようにします。クロックの線は、できるだけ短くします。

## プログラム

ボタンを押している間、最大 3 秒の声を録ります。離すと、スピーカーから再生します。

### [pdm.pio](pdm.pio)

```asm
; PDM マイクから 1 ビットの音を取り込む。1 ビット = 2 サイクル

.program pdm_in
.side_set 1
.wrap_target
    in pins, 1      side 1      ; CLK を上げる瞬間に、マイクの 1 ビットを読む
    nop             side 0      ; CLK を下げる。マイクが次のビットを出す
.wrap
```

### [main.c](main.c)

```c
// ボイスレコーダー。ボタンを押している間に録音し、離すと再生する
#include <math.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "i2s.pio.h"
#include "pdm.pio.h"

#define PIN_BCLK  28        // アンプ。GP29 が LRC、GP30 が DATA
#define PIN_DATA  30
#define PIN_CLK   31        // マイクのクロック
#define PIN_MIC   45        // マイクのデータ
#define PIN_REC   16        // 録音ボタン
#define RATE      48000     // 1 秒の音の数
#define OVER      64        // 1 つの音を作るのに、新しく読むビット数
#define TAPS      1024      // 平均するビット数
#define FRAMES    256       // 1 回に作る音の数 = 5.3 ミリ秒
#define GAIN      16        // 話し声に合わせて大きくする倍率
#define SECONDS   3

#define BLOCK (FRAMES * OVER / 8)               // 1 回に届くバイト数
static uint8_t bits[2][BLOCK] __attribute__((aligned(BLOCK)));
static uint8_t work[TAPS / 8 - OVER / 8 + BLOCK];   // 前回の終わり + 今回の分
static int32_t table[TAPS / 8][256];            // 8 ビット分の答えを、先に計算しておく
static int16_t rec[RATE * SECONDS];
static int32_t dc;
static int mic_dma[2], out_dma;

// ---- 1 ビットの列を、16 ビットの音にする ----
// 中央を重く、端を軽くした平均。高い周波数の雑音だけが消える
static void make_table(void) {
  static float h[TAPS];
  float sum = 0;
  for (int i = 0; i < TAPS; i++) {
    float x = i - (TAPS - 1) / 2.0f, w = 2 * (float)M_PI * i / (TAPS - 1);
    float t = 2 * (float)M_PI * x * 20000 / (RATE * OVER);      // 20 kHz まで通す
    h[i] = sinf(t) / t * (0.42f - 0.5f * cosf(w) + 0.08f * cosf(2 * w));
    sum += h[i];
  }
  for (int k = 0; k < TAPS / 8; k++)
    for (int v = 0; v < 256; v++) {
      float s = 0;
      for (int b = 0; b < 8; b++) s += v & (0x80 >> b) ? h[k * 8 + b] : -h[k * 8 + b];
      table[k][v] = (int32_t)(s / sum * (1 << 24));
    }
}

static void __not_in_flash_func(to_pcm)(const uint8_t *in, int16_t *out) {
  const int keep = TAPS / 8 - OVER / 8;
  memcpy(work + keep, in, BLOCK);
  const uint8_t *p = work;
  for (int i = 0; i < FRAMES; i++, p += OVER / 8) {
    int32_t s = 0;
    for (int k = 0; k < TAPS / 8; k++) s += table[k][p[k]];
    dc += (s - dc) >> 10;                       // 0 からのずれを取り除く
    s = (s - dc) >> 9;                          // 24 ビット → 15 ビット
    s *= GAIN;
    out[i] = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
  }
  memmove(work, work + BLOCK, keep);
}

// ---- 用意 ----
static void setup_mic(PIO pio, uint sm) {
  uint off = pio_add_program(pio, &pdm_in_program);
  pio_sm_config c = pdm_in_program_get_default_config(off);
  sm_config_set_in_pins(&c, PIN_MIC);
  sm_config_set_sideset_pins(&c, PIN_CLK);
  sm_config_set_in_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (RATE * OVER * 2));   // 3.072 MHz
  pio_gpio_init(pio, PIN_CLK);
  pio_gpio_init(pio, PIN_MIC);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_CLK, 1, true);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_MIC, 1, false);
  pio_sm_init(pio, sm, off, &c);

  // 2 つの DMA が、2 つのバッファーへ交互に入れ続ける
  mic_dma[0] = dma_claim_unused_channel(true);
  mic_dma[1] = dma_claim_unused_channel(true);
  for (int i = 0; i < 2; i++) {
    dma_channel_config d = dma_channel_get_default_config(mic_dma[i]);
    channel_config_set_read_increment(&d, false);
    channel_config_set_write_increment(&d, true);
    channel_config_set_ring(&d, true, 11);      // 2^11 = 2048 バイトで先頭へ
    channel_config_set_bswap(&d, true);         // 早いビットを、先のバイトに置く
    channel_config_set_dreq(&d, pio_get_dreq(pio, sm, false));
    channel_config_set_chain_to(&d, mic_dma[1 - i]);
    dma_channel_configure(mic_dma[i], &d, bits[i], &pio->rxf[sm], BLOCK / 4, false);
  }
  dma_channel_start(mic_dma[0]);
  pio_sm_set_enabled(pio, sm, true);
}

static void setup_amp(PIO pio, uint sm) {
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
  pio_sm_set_enabled(pio, sm, true);

  out_dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(out_dma);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_16);   // 同じ音が左右の両方に入る
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(out_dma, &d, &pio->txf[sm], rec, 0, false);
}

// 次のバッファーがいっぱいになるまで待つ
static const uint8_t *next_block(void) {
  static int turn;
  uint ch = mic_dma[turn];
  while (!(dma_hw->intr & (1u << ch))) tight_loop_contents();
  dma_hw->intr = 1u << ch;
  const uint8_t *p = bits[turn];
  turn ^= 1;
  return p;
}

static void setup_all(void) {
  gpio_init(PIN_REC);
  gpio_pull_up(PIN_REC);
  make_table();
  pio_set_gpio_base(pio0, 16);                  // GP16〜47 を使う
  setup_amp(pio0, 0);
  setup_mic(pio0, 1);
}

int main(void) {
  setup_all();
  static int16_t skip[FRAMES];
  while (true) {
    // ボタンを待つ間も変換を続け、マイクとフィルターを落ち着かせておく
    do to_pcm(next_block(), skip); while (gpio_get(PIN_REC));

    int n = 0;
    while (!gpio_get(PIN_REC) && n + FRAMES <= RATE * SECONDS) {
      to_pcm(next_block(), rec + n);
      n += FRAMES;
    }
    dma_channel_set_read_addr(out_dma, rec, false);
    dma_channel_set_trans_count(out_dma, n, true);          // 再生
    while (dma_channel_is_busy(out_dma)) next_block();      // 再生中の音は捨てる
    while (!gpio_get(PIN_REC)) next_block();                // 離すまで待つ
  }
}
```

<details>
<summary>i2s.pio（I2S の回と同じ）</summary>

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

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(recorder C CXX ASM)
pico_sdk_init()

add_executable(recorder main.c)
pico_generate_pio_header(recorder ${CMAKE_CURRENT_LIST_DIR}/i2s.pio)
pico_generate_pio_header(recorder ${CMAKE_CURRENT_LIST_DIR}/pdm.pio)
target_link_libraries(recorder pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(recorder)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/pdm -B build/pdm -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/pdm
```

`build/pdm/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、マイクの模型からの取り込みと、音への変換を確かめています。</b> 録音から再生までの通しの動作と実際の音は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>声が小さいときは、`GAIN` を大きくします。</b> 大きくしすぎると、大きな声で音が割れます。
- <b>録音は 3 秒までです。</b> チップの中のメモリー 520 KB のうち、約 430 KB を使います。ボードの PSRAM 8 MB に入れるように変えると、計算上は約 87 秒まで延ばせます。
- <b>CPU も働きます。</b> 音への変換に、命令の数でコア 1 個の約 3 割を使います。RP2350 にはコアが 2 個あるので、片方に任せることもできます。
- <b>ふつうの ADC の平均とは、効き方が違います。</b> 内蔵の ADC を平均しても、4 倍で 1 ビット分しか良くなりません。目盛りのゆがみも、平均では消えません。

---

[サンプルの一覧へ戻る](../../README.md)
