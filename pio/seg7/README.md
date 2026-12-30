# PIO で 7 セグを光らせる

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/seg7/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードを正面から見た絵。右側の GP32 から GP39 が 7 セグの光る棒へ、左側の GP24 から GP27 が 4 つの桁へつながり、数字が進んでいく" width="420">

時計や電卓でおなじみの、数字の LED です。4 桁を順番に光らせ続ける仕事を、PIO に任せます。

命令は 3 つだけ。CPU が止まっても、数字は消えません。

絵はイメージです。抵抗、トランジスタ、ボタン、電源の配線は省いています。

## 光っているのは、いつも 1 桁だけ

4 桁の数字を全部光らせるには、ふつうなら 32 本の線が要ります。ここでは 12 本です。8 本で形を送り、残りの 4 本で「どの桁か」を選びます。

1 桁ずつ順番に光らせても、1 秒に 125 周もすると、目には 4 桁が同時に光って見えます。

<img src="img/2_slow.webp" alt="速さを選ぶ、7 セグ 4 桁の表示、4 つの桁が光る時間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/seg7/#slow)

## CPU を止めても、消えない

1 つ目は、CPU が自分で桁を切り替える作り方です。2 つ目は、PIO に任せる作り方です。ホームページ版では、CPU を止めたときの違いを見られます。

<img src="img/3_cpu.webp" alt="CPU が切り替える、CPU が切り替える表示、PIO が切り替える、PIO が切り替える表示" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/seg7/#cpu)

## 形も明るさも、数字 2 つで決まる

ホームページ版では、光る棒を押すと、点いたり消えたりします。CPU がメモリーに書くのは、下の 2 つの数だけです。

<img src="img/4_make.webp" alt="a、b、c、d、e、f、g、点、見本の形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/seg7/#make)

## 3 つの命令を、くり返すだけ

CPU は、メモリーに 8 個の数を並べます。1 桁につき「光らせる」と「消す」の 2 個です。あとは DMA と PIO が、同じ表を読み続けます。

- <b>1. 形を出す</b> `out pins, 16` で、桁の番号と光る棒の形を、同時にピンへ出します。
- <b>2. 時間をもらう</b> `out x, 16` で、その形を保つ時間を読みます。
- <b>3. 待つ</b> `jmp x-- hold` で、1 回 1 マイクロ秒ずつ数えます。終わったら次の数へ進みます。

### DMA は、終わらない運び屋

DMA は、CPU の代わりにメモリーからデータを運ぶ回路です。32 バイト読むたびに表の先頭へ戻る「リング」と、RP2350 で加わった「終わりなし」の設定を使うので、一度始めれば手がかかりません。

## 配線

「カソードコモン」の、赤い 4 桁の 7 セグを使います。桁のピンの前には、NPN トランジスタを 1 個ずつ入れます。

<img src="img/5_wire.webp" alt="GP32 から GP39 を、330 オームを通して 7 セグの a、b、c、d、e、f、g、点へつなぐ。GP24 から GP27 は 1 キロオームを通してトランジスタのベースへ。コレクタは桁 1 から 4 へ、エミッタは GND へ。ボタンは GP16 と GP17 と GND の間" width="760">

### なぜトランジスタが要るのか

1 桁を全部光らせると、8 本分で約 30 mA になります。ピン 1 本で受けるには多すぎるので、2N3904 や 2SC1815 などのトランジスタに任せます。

### 抵抗は、光る棒の側に 8 本

330 Ω で、1 本あたり約 4 mA です。桁の側に 1 本だけ入れると、光る棒の数で明るさが変わってしまいます。

## プログラム

電源を入れてからの時間を、0.1 秒ずつ表示します。GP16 のボタンで明るさが変わり、GP17 のボタンを押している間は CPU が止まります。

### [seg7.pio](seg7.pio)

```asm
; 1 語 = 出す形 (下の 16 ビット) + 光らせる時間 (上の 16 ビット)
.program seg7
.wrap_target
    out pins, 16        ; 桁と形を、いっぺんに出す
    out x, 16           ; 待つ時間をもらう
hold:
    jmp x-- hold        ; 1 回で 1 マイクロ秒
.wrap
```

### [main.c](main.c)

```c
// 7 セグ 4 桁のタイマー。光らせ続けるのは PIO と DMA で、CPU は表を書き換えるだけ
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "seg7.pio.h"

#define PIN_BRIGHT 16       // ボタン。GND との間につなぐ。押すたびに明るさが変わる
#define PIN_STOP   17       // ボタン。押している間、CPU を止める
#define PIN_DIGIT  24       // GP24〜27 が桁 (左から)。トランジスタへ
#define PIN_SEG    32       // GP32〜39 が a、b、c、d、e、f、g、点
#define SLOT       2000     // 1 桁の持ち時間 (マイクロ秒)。4 桁で 8 ミリ秒 = 1 秒に 125 周

// 1 桁につき 2 語: 光らせる、消す。DMA がくり返し読むので、32 バイトの境目に置く
static volatile uint32_t table[4][2] __attribute__((aligned(32)));

static const uint8_t shape[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };

// digit 番目の桁を、seg の形で光らせる。bright は 1〜95 (%)
static void show(int digit, uint8_t seg, int bright) {
  uint32_t on = SLOT * bright / 100;            // 命令 3 つ分の 3 マイクロ秒を引いて渡す
  table[digit][0] = (on - 3) << 16 | seg << 8 | 1u << digit;
  table[digit][1] = (SLOT - on - 3) << 16;
}

static void show_time(uint32_t tenths, int bright) {
  uint32_t v = tenths % 10000;
  for (int d = 3; d >= 0; d--, v /= 10) {
    uint8_t seg = shape[v % 10];
    if (d == 2) seg |= 0x80;                    // 小数点
    if (d < 2 && v == 0) seg = 0;               // 左の余分な 0 は消す
    show(d, seg, bright);
  }
}

static void seg7_init(void) {
  PIO pio = pio0;
  uint sm = pio_claim_unused_sm(pio, true);
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  uint off = pio_add_program(pio, &seg7_program);
  pio_sm_config c = seg7_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DIGIT, 16);    // GP24〜39。間の GP28〜31 は PIO につながないので動かない
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 1e6f);     // 1 命令 = 1 マイクロ秒
  for (uint i = 0; i < 4; i++) pio_gpio_init(pio, PIN_DIGIT + i);
  for (uint i = 0; i < 8; i++) pio_gpio_init(pio, PIN_SEG + i);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_DIGIT, 4, true);
  pio_sm_set_consecutive_pindirs(pio, sm, PIN_SEG, 8, true);
  pio_sm_init(pio, sm, off, &c);

  int dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(dma);
  channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
  channel_config_set_ring(&d, false, 5);        // 32 バイト読んだら、表の先頭に戻る
  dma_channel_configure(dma, &d, &pio->txf[sm], table, dma_encode_endless_transfer_count(), true);
  pio_sm_set_enabled(pio, sm, true);
}

int main(void) {
  static const uint8_t level[] = { 50, 95, 5, 20 };
  int bright = 0;
  bool was = false;
  for (uint p = PIN_BRIGHT; p <= PIN_STOP; p++) {
    gpio_init(p);
    gpio_pull_up(p);
  }
  show_time(0, level[bright]);
  seg7_init();

  while (true) {
    show_time(time_us_64() / 100000, level[bright]);
    bool now = !gpio_get(PIN_BRIGHT);
    if (now && !was) bright = (bright + 1) % count_of(level);
    was = now;
    while (!gpio_get(PIN_STOP)) tight_loop_contents();        // CPU はここで足踏み。それでも消えない
    sleep_ms(20);
  }
}
```

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(seg7 C CXX ASM)
pico_sdk_init()

add_executable(seg7 main.c)
pico_generate_pio_header(seg7 ${CMAKE_CURRENT_LIST_DIR}/seg7.pio)
target_link_libraries(seg7 pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(seg7)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/seg7 -B build/seg7 -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/seg7
```

`build/seg7/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、数字の形、明るさ、桁の切り替わり、CPU を止めたときの動きを確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>「アノードコモン」の 7 セグは、このままでは光りません。</b> 電流の向きが逆だからです。買う前に、品名の説明を確かめてください。
- <b>青や白の 7 セグは、3.3 V では暗いか、光りません。</b> 光り始めるのに 3 V ほど要るためです。赤を選んでください。
- <b>明るさは 95 % までにします。</b> 次の桁へ移る前に少し消しておかないと、トランジスタが切れるのが遅れ、隣の数字がうっすら重なります。
- <b>点く場所は、品によって足の並びが違います。</b> a〜g と桁の番号を、データシートで確かめてからつないでください。
- <b>ピン番号は、初めの 1 つだけ変えられます。</b> 桁と形は、16 本のひと続きの中に置きます。間の GP28〜31 は、ほかの用途に使えます。

---

[サンプルの一覧へ戻る](../../README.md)
