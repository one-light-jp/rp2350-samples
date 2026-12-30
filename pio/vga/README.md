# PIO で画面を映す

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/vga/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードから 10 本の線が抵抗の基板へつながり、VGA のケーブルでモニターへ。モニターにはブロック崩しが映っている" width="420">

モニターの画面は、左上から右下へ、1 点ずつ描かれています。PIO がその速さに合わせて、色を 1 秒に 2,500 万回のペースで送ります。

抵抗 10 本と VGA 端子だけで、640×480、256 色の画面が出ます。CPU は、ゲームに専念できます。

絵はイメージです。電源、GND、ボタンの配線は省いています。

## 遊んでみる

サンプルプログラムと同じ動きのブロック崩しです。左右のボタンか、キーボードの ← と → で板を動かします。

<img src="img/2_play.webp" alt="ブロック崩しの画面" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/vga/#play)

## 画面は、左上から順に描かれる

白い十字が、今送っている点です。1 行を送り終えると、横の同期（HSYNC）を 0 にして「次の行へ」と伝えます。灰色の部分は、画面の外で待つ時間です。

<img src="img/3_scan.webp" alt="画面の外の待ち時間も含めた、1 画面分の送る順番、この行の HSYNC、VSYNC、色の信号" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/vga/#scan)

## 3 つの係が、足並みをそろえる

PIO には、小さなプログラムを同時に動かすステートマシンが 4 個あります。そのうち 3 個で、仕事を分けます。

- <b>1. 横の係</b> 1 ピクセルずつ数え、800 ピクセルごとに HSYNC を 0 にします。同時に、`irq 0` で縦の係へ合図します。
- <b>2. 縦の係</b> 合図を数え、525 行ごとに VSYNC を 0 にします。絵のある 480 行だけ、`irq 1` で色の係へ合図します。
- <b>3. 色の係</b> 合図から 144 ピクセル待ち、8 本の線に色を 640 回出します。色は、DMA がメモリーから運びます。

### もし、足並みがずれたら

色を送る長さが、モニターの数え方とずれたときの映り方です。ホームページ版では、ずれの大きさを変えて、映り方をゆっくり見られます。

<img src="img/4_how.webp" alt="ずれたときに、モニターへ映る画面" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/vga/#how)

## 抵抗だけで、色を作る

モニターは、赤、緑、青の線の電圧で明るさを決めます。0 V が黒、0.7 V が最大です。線を 0 と 1 で切り替えると、抵抗の比で電圧が変わります。ホームページ版では、線を押して切り替えられます。

<img src="img/5_color.webp" alt="8 本の線の 0 と 1" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/vga/#color)

### 線の数と、色の数

<img src="img/6_color.webp" alt="色の数、選んだ色の数で表した、夕焼けの絵" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/vga/#color)

## 配線

抵抗は 10 本です。モニターの中にも 1 色につき 75 Ω の抵抗があり、それと分け合って 0.7 V になります。

<img src="img/7_wire.webp" alt="GP39、38、37 を 470、1k、2k の抵抗で VGA の 1 番 赤へ。GP36、35、34 を 470、1k、2k で 2 番 緑へ。GP33、32 を 390、820 で 3 番 青へ。GP40 を 100 で 13 番 HSYNC へ、GP41 を 100 で 14 番 VSYNC へ。GND は 5、6、7、8、10 番へ。ボタンは GP16 と GP17 を GND との間に" width="760">

### 音も出せます

GP28〜30 に [I2S の回](https://www.one-light.jp/product/rp2350b/pio/i2s/#wire)のアンプをつなぐと、効果音が鳴ります。つながなくても、ゲームは動きます。

### HDMI のモニターで見るとき

「VGA 入力、HDMI 出力」の変換器を使います。逆向きの「HDMI 入力、VGA 出力」の物では映りません。

## プログラム

PIO のプログラム 3 本と、ブロック崩しです。

### [vga.pio](vga.pio)

```asm
; VGA 640×480。3 つのステートマシンが、irq で足並みをそろえる

; 横の同期。1 サイクル = 1 ピクセル。1 行 = 800 ピクセル
.program vga_hsync
.side_set 1
.wrap_target
    irq 0           side 0 [15]     ; 行の始まりを、縦の係に知らせる
    set x, 3        side 0 [15]
low:
    jmp x-- low     side 0 [15]     ; 0 を 96 ピクセル
    set x, 31       side 1 [15]
high1:
    jmp x-- high1   side 1 [15]
    set x, 9        side 1 [15]
high2:
    jmp x-- high2   side 1 [15]     ; 1 を 704 ピクセル
.wrap

; 縦の同期。行を数える。1 画面 = 525 行
.program vga_vsync
    pull                            ; 479 を受け取る
.wrap_target
    mov x, osr
draw:
    wait 1 irq 0
    irq 1                           ; 絵のある行だけ、色の係を動かす
    jmp x-- draw                    ; 480 行
    set y, 9
front:
    wait 1 irq 0
    jmp y-- front                   ; 絵のない 10 行
    wait 1 irq 0
    set pins, 0                     ; 縦の同期を 2 行
    wait 1 irq 0
    wait 1 irq 0
    set pins, 1
    set y, 31
back:
    wait 1 irq 0
    jmp y-- back                    ; 残り。合わせて 33 行
.wrap

; 色。1 ピクセル = 6 サイクル
.program vga_rgb
    out y, 32                       ; 639 を受け取る
.wrap_target
    wait 1 irq 1
    set x, 26
skip:
    jmp x-- skip    [31]            ; 27 × 32 サイクル = 144 ピクセル待つ
    mov x, y
pixel:
    out pins, 8     [4]             ; 8 本に 1 ピクセルの色を出す
    jmp x-- pixel                   ; 640 回
    mov pins, null                  ; 絵の外は、必ず黒にする
.wrap
```

### [main.c](main.c)

```c
// VGA モニターで遊ぶブロック崩し。640×480、256 色、60 Hz
#include <math.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "i2s.pio.h"
#include "vga.pio.h"

#define PIN_LEFT   16       // ボタン。GND との間につなぐ
#define PIN_RIGHT  17
#define PIN_BCLK   28       // アンプ（なくてもよい）。GP29 が LRC、GP30 が DATA
#define PIN_DATA   30
#define PIN_RGB    32       // GP32〜33 が青、GP34〜36 が緑、GP37〜39 が赤
#define PIN_HSYNC  40
#define PIN_VSYNC  41
#define W 640
#define H 480

static uint8_t screen[H][W] __attribute__((aligned(4)));    // 1 ピクセル = 1 バイト
static uint8_t *const top = screen[0];

// ---- 画面を送り続ける。始めたあと、CPU は何もしなくてよい ----
static void setup_vga(PIO pio) {
  const uint hs = 0, vs = 1, rgb = 2;
  pio_set_gpio_base(pio, 16);                   // GP16〜47 を使う
  for (int i = 0; i < 8; i++) pio_gpio_init(pio, PIN_RGB + i);
  pio_gpio_init(pio, PIN_HSYNC);
  pio_gpio_init(pio, PIN_VSYNC);

  uint off = pio_add_program(pio, &vga_hsync_program);
  pio_sm_config c = vga_hsync_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_HSYNC);
  sm_config_set_clkdiv_int_frac8(&c, 6, 0);     // 150 MHz ÷ 6 = 25 MHz
  pio_sm_set_consecutive_pindirs(pio, hs, PIN_HSYNC, 1, true);
  pio_sm_init(pio, hs, off, &c);

  off = pio_add_program(pio, &vga_vsync_program);
  c = vga_vsync_program_get_default_config(off);
  sm_config_set_set_pins(&c, PIN_VSYNC, 1);
  pio_sm_set_pins_with_mask64(pio, vs, 1ull << PIN_VSYNC, 1ull << PIN_VSYNC);
  pio_sm_set_consecutive_pindirs(pio, vs, PIN_VSYNC, 1, true);
  pio_sm_init(pio, vs, off, &c);
  pio_sm_put(pio, vs, H - 1);

  off = pio_add_program(pio, &vga_rgb_program);
  c = vga_rgb_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_RGB, 8);
  sm_config_set_out_shift(&c, true, true, 32);  // 左のピクセルから順に出す
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  pio_sm_set_consecutive_pindirs(pio, rgb, PIN_RGB, 8, true);
  pio_sm_init(pio, rgb, off, &c);
  pio_sm_put(pio, rgb, W - 1);

  // 1 つ目の DMA が 1 画面を送り、2 つ目が読む場所を先頭に戻して、また始める
  int send = dma_claim_unused_channel(true), again = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(send);
  channel_config_set_dreq(&d, pio_get_dreq(pio, rgb, true));
  channel_config_set_chain_to(&d, again);
  dma_channel_configure(send, &d, &pio->txf[rgb], screen, W * H / 4, false);
  d = dma_channel_get_default_config(again);
  channel_config_set_read_increment(&d, false);
  dma_channel_configure(again, &d, &dma_hw->ch[send].al3_read_addr_trig, &top, 1, true);

  pio_enable_sm_mask_in_sync(pio, 1u << hs | 1u << vs | 1u << rgb);
}

// ---- 効果音。I2S の回と同じアンプへ送る ----
#define BEEP 2400                               // 50 ミリ秒
static int16_t beep[3][BEEP];
static int beep_dma;

static void setup_sound(PIO pio) {
  static const float hz[3] = { 440, 880, 160 };  // 板、ブロック、落とした
  for (int n = 0; n < 3; n++)
    for (int i = 0; i < BEEP; i++)
      beep[n][i] = (int16_t)(5000 * sinf(2 * (float)M_PI * hz[n] * i / 48000) * (BEEP - i) / BEEP);
  pio_set_gpio_base(pio, 16);
  uint off = pio_add_program(pio, &i2s_out_program);
  pio_sm_config c = i2s_out_program_get_default_config(off);
  sm_config_set_out_pins(&c, PIN_DATA, 1);
  sm_config_set_sideset_pins(&c, PIN_BCLK);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (48000 * 32 * 2));
  for (uint p = PIN_BCLK; p <= PIN_DATA; p++) pio_gpio_init(pio, p);
  pio_sm_set_consecutive_pindirs(pio, 0, PIN_BCLK, 3, true);
  pio_sm_init(pio, 0, off + i2s_out_offset_start, &c);
  pio_sm_set_enabled(pio, 0, true);
  beep_dma = dma_claim_unused_channel(true);
  dma_channel_config d = dma_channel_get_default_config(beep_dma);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_16);   // 同じ音が左右の両方に入る
  channel_config_set_dreq(&d, pio_get_dreq(pio, 0, true));
  dma_channel_configure(beep_dma, &d, &pio->txf[0], beep[0], 0, false);
}

static void play(int n) {
  if (dma_channel_is_busy(beep_dma)) return;
  dma_channel_transfer_from_buffer_now(beep_dma, beep[n], BEEP);
}

// ---- ゲーム ----
#define COLS 10
#define ROWS 6
#define BALL 12
#define PAD_W 96
#define PAD_Y 440
static const uint8_t color[ROWS] = { 0xe0, 0xf0, 0xfc, 0x1c, 0x1b, 0x83 };   // 赤 橙 黄 緑 水色 紫
static bool block[ROWS][COLS];
static int left, balls, pad, x, y, dx, dy;

static void box(int bx, int by, int w, int h, uint8_t c) {
  for (int i = 0; i < h; i++) memset(&screen[by + i][bx], c, w);
}

static void draw_block(int r, int c) {
  box(c * 64 + 2, 48 + r * 24, 60, 20, block[r][c] ? color[r] : 0);
}

static void new_ball(void) {
  x = pad + PAD_W / 2; y = 300; dx = 2; dy = 6;
}

static void new_game(void) {
  memset(screen, 0, sizeof screen);
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) {
      block[r][c] = true;
      draw_block(r, c);
    }
  left = ROWS * COLS; balls = 3; pad = (W - PAD_W) / 2;
  for (int i = 0; i < balls; i++) box(8 + i * 20, 12, 12, 12, 0xff);
  new_ball();
}

// 1 画面に 1 回。動く物を消し、動かし、描き直す
static void step(bool go_left, bool go_right) {
  box(x, y, BALL, BALL, 0);
  for (int i = 0; i < 4; i++) {                 // ボールの四隅にあったブロックを描き直す
    int r = (y + (i & 1) * (BALL - 1) - 48) / 24, c = (x + (i >> 1) * (BALL - 1)) / 64;
    if (r >= 0 && r < ROWS) draw_block(r, c);
  }
  box(pad, PAD_Y, PAD_W, 12, 0);
  if (go_left && pad >= 6) pad -= 6;
  if (go_right && pad <= W - PAD_W - 6) pad += 6;
  x += dx; y += dy;
  if (x < 0) { x = 0; dx = -dx; }
  if (x > W - BALL) { x = W - BALL; dx = -dx; }
  if (y < 28) { y = 28; dy = -dy; }

  int r = (y + BALL / 2 - 48) / 24, c = (x + BALL / 2) / 64;   // ボールの中心にあるブロック
  if (y + BALL / 2 >= 48 && r < ROWS && block[r][c]) {
    block[r][c] = false;
    draw_block(r, c);
    dy = -dy; left--; play(1);
  }
  if (dy > 0 && y + BALL >= PAD_Y && y < PAD_Y && x + BALL > pad && x < pad + PAD_W) {
    dx = (x + BALL / 2 - pad - PAD_W / 2) / 8;    // 当たった場所で、跳ね返る向きが変わる
    dy = -dy; y = PAD_Y - BALL; play(0);
  }
  if (y > H - BALL) {                           // 落とした
    play(2);
    box(8 + --balls * 20, 12, 12, 12, 0);
    new_ball();
  }
  if (balls == 0 || left == 0) new_game();
  box(pad, PAD_Y, PAD_W, 12, 0xff);
  box(x, y, BALL, BALL, 0xff);
}

static void setup_all(void) {
  gpio_init(PIN_LEFT);  gpio_pull_up(PIN_LEFT);
  gpio_init(PIN_RIGHT); gpio_pull_up(PIN_RIGHT);
  new_game();
  setup_vga(pio0);
  setup_sound(pio1);
}

int main(void) {
  setup_all();
  while (true) {
    while (!gpio_get(PIN_VSYNC)) tight_loop_contents();
    while (gpio_get(PIN_VSYNC)) tight_loop_contents();      // 絵を送っていない時間に入った
    step(!gpio_get(PIN_LEFT), !gpio_get(PIN_RIGHT));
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
project(breakout C CXX ASM)
pico_sdk_init()

add_executable(breakout main.c)
pico_generate_pio_header(breakout ${CMAKE_CURRENT_LIST_DIR}/i2s.pio)
pico_generate_pio_header(breakout ${CMAKE_CURRENT_LIST_DIR}/vga.pio)
target_link_libraries(breakout pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_add_extra_outputs(breakout)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/vga -B build/vga -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/vga
```

`build/vga/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、同期の時間、全部の画素、ゲームの動きを確かめています。</b> 本物のモニターでの映りは、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>規格より、わずかに遅い信号です。</b> 規格は 25.175 MHz ですが、150 MHz を 6 で割った 25 MHz を使います。更新は 1 秒に 59.5 回です。多くのモニターが受けられる範囲ですが、映らない機種があるかもしれません。
- <b>画面だけで、約 307 KB を使います。</b> チップの中のメモリーは 520 KB なので、2 画面分は入りません。
- <b>描き換えは、絵を送っていない間に。</b> VSYNC が 0 になってから約 1.1 ミリ秒が、その時間です。長い描き換えをすると、途中の絵が見えることがあります。
- <b>クロックを変えるときは、割る数も変えます。</b> 色の係は「150 MHz で 1 ピクセル 6 サイクル」と決めて書いています。
- <b>抵抗を省かないでください。</b> 3.3 V をそのまま色の線につなぐと、モニターやボードを傷めるおそれがあります。

---

[サンプルの一覧へ戻る](../../README.md)
