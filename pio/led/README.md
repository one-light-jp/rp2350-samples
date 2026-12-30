# PIO で虹を流す

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/led/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの GP44 から、電圧を変える部品を通って、8 個のカラー LED が数珠つなぎになり、虹が流れる絵" width="420">

WS2812B は、1 本の線で何個でもつなげる、フルカラーの LED です。1 個ずつ、好きな色で光らせられます。

そのかわり、線を上げ下げする時間に厳しい決まりがあります。1000 万分の 1 秒を数えるのが得意な PIO に、ぴったりの相手です。

絵はイメージです。電源、GND、抵抗、ボタンの配線は省いています。

## 0 は短く、1 は長く

1 個の LED に送るのは、緑、赤、青の明るさです。それぞれ 8 ビットで、合わせて 24 ビット。線を 1 にしておく時間で、0 と 1 を書き分けます。

<img src="img/2_bit.webp" alt="24 ビットの波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/led/#bit)

0 は 300 ナノ秒、1 は 700 ナノ秒だけ、線を 1 にします。24 ビットを送るのに 31.2 マイクロ秒です。

## 先頭の 1 つを取って、残りを渡す

LED は、最初に来た 24 ビットを自分の色として受け取ります。そのあとに来た分は、形を整えて次へ流します。番地を決める必要はありません。

<img src="img/3_relay.webp" alt="5 つの色が、順番に 5 個の LED へ届く図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/led/#relay)

## 少し遅れるだけで、違う色になる

CPU がピンを上げ下げすると、割り込みが入ったときに遅れます。1 ビット目の「0」を下げるのが遅れたら、どうなるでしょう。送りたい色は、赤です。

<img src="img/4_late.webp" alt="CPU が作る、CPU が作る波形、PIO が作る、PIO が作る波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/led/#late)

## 4 命令で、1 ビット

1 命令を 100 ナノ秒にして、待つ長さを命令に書き込みます。1 ビットは、いつも 13 個分です。

- <b>1. 線を 0 にして、待つ</b> `out x, 1` で次の 1 ビットをもらいます。なければ、線は 0 のまま止まります。
- <b>2. 線を 1 にする</b> `jmp !x short` で、0 か 1 かを見ます。ここまでの 300 ナノ秒は、どちらも同じです。
- <b>3. 1 なら、そのまま延ばす</b> 0 ならすぐ線を下げます。1 なら 400 ナノ秒延ばしてから、1 へ戻ります。

### 何も送らないことが、合図になる

線が 280 マイクロ秒より長く 0 のままだと、LED は「全員に届いた」と判断し、いっせいに色を変えます。データが切れると線が 0 で止まる PIO の性質が、そのまま合図になります。

## 配線

LED は 5 V で動き、3.7 V ほどより高くないと、確実には 1 と読みません。ボードの信号は 3.3 V なので、5 V に変える IC を間に入れます。

<img src="img/5_wire.webp" alt="GP44 を 74AHCT1G125 の 2 番 A へ、4 番 Y から 470 オームを通して 1 個目の LED の DIN へ。DOUT を次の DIN へつなぐ。LED と IC の電源は 5 V、GND は共通。ボタンは GP16 と GND の間" width="760">

### 電流に気をつける

1 個をまぶしい白で光らせると、約 60 mA。8 個で 0.5 A 近くになります。サンプルは明るさを 6 分の 1 ほどに抑えています。

### 電源のそばにコンデンサを

5 V と GND の間に、LED 1 個ごとに 0.1 µF を、入口に 100 µF 以上を入れます。いっせいに色が変わるときの、電圧の揺れを抑えます。

## プログラム

ボタンを押すたびに、虹、走る光、ゆっくりした明滅に変わります。

### [ws2812.pio](ws2812.pio)

```asm
; 1 命令の長さは 100 ナノ秒。1 ビットは 13 個分 = 1.3 マイクロ秒
.program ws2812
.side_set 1
.wrap_target
next_bit:
    out x, 1        side 0 [5]  ; 線を 0 に。次の 1 ビットをもらう。なければ 0 のまま待つ
    jmp !x short    side 1 [2]  ; 線を 1 に。ここまでは 0 も 1 も同じ
    jmp next_bit    side 1 [3]  ; 1 なら、そのまま長く
short:
    nop             side 0 [3]  ; 0 なら、早めに 0 へ戻す
.wrap
```

### [main.c](main.c)

```c
// カラー LED (WS2812B) 8 個に、虹を流す。ボタンで模様が変わる
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"

#define PIN_LED    44       // 5 V への変換を通して、1 個目の DIN へ
#define PIN_BUTTON 16       // ボタン。GND との間につなぐ
#define LEDS       8
#define BRIGHT     40       // 明るさの上限 (0〜255)。上げると電流も増える

static uint32_t frame[LEDS];        // 1 個につき 1 語。上から 緑、赤、青
static int dma;

static uint32_t color(int r, int g, int b) {
  return (uint32_t)(g * BRIGHT / 255) << 24 | (r * BRIGHT / 255) << 16 | (b * BRIGHT / 255) << 8;
}

// 色の輪。h は 0〜767 で、赤 → 緑 → 青 → 赤
static uint32_t wheel(int h) {
  h %= 768;
  int up = h % 256, down = 255 - up;
  if (h < 256) return color(down, up, 0);
  if (h < 512) return color(0, down, up);
  return color(up, 0, down);
}

static void draw(int mode, uint32_t t) {
  for (int i = 0; i < LEDS; i++) {
    int level = t % 200 < 100 ? t % 100 : 99 - t % 100;       // 0 → 99 → 0
    if (mode == 0) frame[i] = wheel(t * 4 + i * 768 / LEDS);                // 虹が流れる
    if (mode == 1) frame[i] = i == (int)(t / 8 % LEDS) ? wheel(t) : 0;      // 1 個ずつ走る
    if (mode == 2) frame[i] = color(level * 2, level, level / 4);           // ゆっくり明滅
  }
}

static void led_init(void) {
  PIO pio = pio0;
  uint sm = pio_claim_unused_sm(pio, true);
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &ws2812_program);
  pio_sm_config c = ws2812_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_LED);
  sm_config_set_out_shift(&c, false, true, 24); // 上のビットから 24 個送ったら、次の語へ
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 10e6f);    // 1 命令 = 100 ナノ秒
  pio_gpio_init(pio, PIN_LED);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_LED, 1, true);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);

  dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma, &d, &pio->txf[sm], NULL, 0, false);
}

int main(void) {
  int mode = 0;
  bool was = false;
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  led_init();
  for (uint32_t t = 0;; t++) {
    bool now = !gpio_get(PIN_BUTTON);
    if (now && !was) mode = (mode + 1) % 3;
    was = now;
    draw(mode, t);
    dma_channel_transfer_from_buffer_now(dma, frame, LEDS);   // 送るのは DMA と PIO。0.25 ミリ秒で終わる
    sleep_ms(20);                               // 次まで線が 0 のまま。これが「表示して」の合図になる
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(led C CXX ASM)
pico_sdk_init()

add_executable(led main.c)
pico_generate_pio_header(led ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_link_libraries(led pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(led)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/led -B build/led -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/led
```

`build/led/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、送る波形、8 個分の色、3 種類の LED の時間の決まりに合うことを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>まぶしさに注意します。</b> 明るくした LED を、近くで見つめないでください。確かめるときは、明るさを低くしておきます。
- <b>時間の決まりは、型番や版で少し違います。</b> このサンプルの長さは、WS2812B の新旧 2 つの版と、SK6812MINI-E の資料の範囲に入るように選びました。
- <b>最初の 1 個が壊れると、その先は光りません。</b> 1 本の線で順に渡しているためです。光らないときは、光らない最初の LED と、その手前を疑います。
- <b>LED の電源を切ったまま、信号を送らないでください。</b> 信号の線から電気が入り、LED を傷めることがあります。

---

[サンプルの一覧へ戻る](../../README.md)
