# PIO で CAN を話す

> [!WARNING]
> **RP2350Bボードの実機と、本物の CAN の線では未確認です。** Pico 2 では、1 つのチップの中に 2 台分を作って確かめました。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/can/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードがトランシーバーを通して 2 本の線につながり、もう 1 台のボードの LED をつける絵" width="420">

CAN は、車や工場の機械で使われる通信です。2 本の線に何台もつながり、同時に話し始めても、データが壊れません。

RP2350 に CAN の専用回路はありません。PIO が 1 ビットずつ送って聞き、2 個目の CPU コアが読み解きます。

絵はイメージです。電源、GND、ボタン、LED の配線は省いています。

## 同時に話したら、小さい番号が勝つ

3 台が、同時に送り始めます。線は「だれかが 0 を出せば 0」になります。1 を出したのに 0 が聞こえたら、自分より優先度の高い人がいるとわかり、すぐに黙ります。

<img src="img/2_arb.webp" alt="A の ID、B の ID、C の ID、3 台が出すビットと、線の値" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/can/#arb)

## 1 ビットの間違いも、見逃さない

1 回に送るひとまとまりを「フレーム」と呼びます。四角がビットです。ホームページ版では、ビットを押して途中で壊し、受け取る側がどう気づくかを見られます。

<img src="img/3_frame.webp" alt="1 番目、始まり、0、2 番目、ID、0、3 番目、ID、0、4 番目、ID、1、5 番目、ID、0、6 番目、ID、0、7 番目、ID、0、8 番目、ID、0、9 番目、ID、0、10 番目、詰めもの、1、11 番目、ID、0、12 番目、ID、0、13 番目、ID、0、14 番目、種類と長さ、0、15 番目、種類と長さ、0、16 番目、詰めもの、1、17 番目、種類と長さ、0、18 番目、種類と長さ、0、19 番目、種類と長さ、0、20 番目、種類と長さ、0、21 番目、種類と長さ、1、22 番目、データ、0、23 番目、データ、0、24 番目、データ、0、25 番目、データ、0、26 番目、データ、0、27 番目、詰めもの、1、28 番目、データ、0、29 番目、データ、0、30 番目、データ、1、31 番目、検査（CRC）、0、32 番目、検査（CRC）、0、33 番目、検査（CRC）、0、34 番目、検査（CRC）、1、35 番目、検査（CRC）、1、36 番目、検査（CRC）、1、37 番目、検査（CRC）、0、38 番目、検査（CRC）、1、39 番目、検査（CRC）、1、40 番目、検査（CRC）、0、41 番目、検査（CRC）、0、42 番目、検査（CRC）、0、43 番目、検査（CRC）、0、44 番目、検査（CRC）、1、45 番目、検査（CRC）、1、46 番目、返事と終わり、1、47 番目、返事と終わり、0、48 番目、返事と終わり、1、49 番目、返事と終わり、1、50 番目、返事と終わり、1、51 番目、返事と終わり、1、52 番目、返事と終わり、1、53 番目、返事と終わり、1、54 番目、返事と終わり、1、55 番目、返事と終わり、1" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/can/#frame)

## 時計が少しずれていても、読める

CAN には、クロックの線がありません。受ける側は、1 から 0 に変わる瞬間を見つけるたびに、数え始めを合わせ直します。丸が、読む瞬間です。

<img src="img/4_sync.webp" alt="合わせ直すか、線の波形と、読む瞬間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/can/#sync)

わかりやすいように、大きくずらしています。水晶を使うボードどうしなら、ずれはふつう 0.01 % ほどです。

## 時間は PIO、意味は CPU

CAN は、読んだ 1 ビットに応じて、次のビットで返事をする通信です。250 kbit/s なら、考える時間は 1.2 マイクロ秒しかありません。そこで、仕事を 3 つに分けます。

- <b>1. PIO が、時間を守る</b> 1 ビットを 40 に分け、先頭で送り、28 番目で読みます。読んだら CPU に渡し、次に送る 1 ビットをもらいます。
- <b>2. コア 1 が、読み解く</b> 競争の勝ち負け、余分に入れたビット、間違いの検査、返事を、1 ビットごとに判断します。
- <b>3. コア 0 は、自由に使える</b> `can_send` と `can_receive` を呼ぶだけです。アプリの処理が長引いても、通信は止まりません。

### 送り直しも、自動です

間違いを見つけた人は、0 を 6 個続けて出します。わざと決まりを破ることで、全員がそのフレームを捨てます。送った人は、線が空くのを待って、もう一度送ります。

## 配線

マイコンと 2 本の線の間に、「CAN トランシーバー」という IC を入れます。3.3 V で動く SN65HVD230 の例です。同じ物を 2 組作り、CANH どうし、CANL どうしをつなぎます。

<img src="img/5_wire.webp" alt="GP10 をトランシーバーの 1 番 D へ、4 番 R を GP11 へ。3 番 VCC は 3.3 V、2 番 GND と 8 番 RS は GND へ。7 番 CANH と 6 番 CANL の間に 120 オームの抵抗を入れ、もう 1 台へつなぐ。ボタンは GP16、LED は GP32、番号を選ぶ線は GP17" width="760">

### 抵抗は、線の両端に 1 本ずつ

120 Ω の抵抗を、いちばん端の 2 台だけに付けます。信号の跳ね返りを防ぐためです。3 台目からは付けません。抵抗が初めから載ったモジュールも多いので、確かめてください。

### 片方だけ、GP17 を GND へ

2 台に同じプログラムを書き込みます。GP17 を GND につないだほうが 0x200、つながないほうが 0x100 を名乗ります。GND どうしも、必ずつないでください。

## プログラム

ボタンを押すと、相手のボードの LED がつきます。届いた内容は、UART（GP0）にも表示します。

### [can.pio](can.pio)

```asm
; CAN の 1 ビットを送り、同時に受ける。1 ビット = 40 サイクル
; CPU は、受けた 1 ビットごとに、次に送る 1 ビットを返す

.program can_bit
.wrap_target
begin:
    out x, 1                ; 次に送るビットをもらう
    mov pins, x             ; 線に出す。0 が強く、1 は手を離した状態
    jmp !x strong
sync:
    set y, 11               ; 1 を送っている間は、ほかの人の声を聞く
low:
    jmp pin high
    jmp y-- low
    in null, 1      [10]    ; 0 と読んだ
    jmp begin
high:
    jmp y-- check
    in x, 1                 ; 1 と読んだ
    set y, 3        [1]
early:
    jmp pin still           ; 予定より早く 0 になったら、次のビットを始める
    jmp begin
still:
    jmp y-- early
    jmp begin
check:
    jmp pin high
    jmp sync                ; 1 から 0 に変わった。ここを始まりとして数え直す
strong:
    nop             [24]    ; 0 を送っている間は、数え直さない
    in pins, 1      [11]
.wrap
```

### [main.c](main.c)

```c
// 2 台のボードを CAN でつなぐ。ボタンを押すと、相手の LED がつく
// 同じプログラムを 2 台に書き込み、片方だけ GP17 を GND につなぐ (ボタンなら、押しながら RESET)
#include <stdio.h>
#include "pico/stdlib.h"
#include "can.h"

#define PIN_TX      10      // トランシーバーの TXD (D)
#define PIN_RX      11      // トランシーバーの RXD (R)
#define PIN_BUTTON  16
#define PIN_LED     32
#define PIN_ID      17
#define PIN_DIGIT   24      // 7 セグで代用するときの桁 1。LED をつなぐなら使わない

int main(void) {
  stdio_init_all();
  gpio_init(PIN_LED);
  gpio_set_dir(PIN_LED, GPIO_OUT);
  gpio_init(PIN_DIGIT);
  gpio_set_dir(PIN_DIGIT, GPIO_OUT);
  gpio_put(PIN_DIGIT, 1);
  gpio_init(PIN_BUTTON); gpio_pull_up(PIN_BUTTON);
  gpio_init(PIN_ID);     gpio_pull_up(PIN_ID);
  sleep_ms(1);
  uint32_t me = gpio_get(PIN_ID) ? 0x100 : 0x200;     // 小さいほうが優先

  can_start(PIN_TX, PIN_RX, 250000);
  absolute_time_t next = get_absolute_time();
  uint8_t count = 0;
  while (true) {
    can_frame f;
    if (time_reached(next)) {                   // 0.05 秒ごとに、ボタンの様子を送る
      next = delayed_by_ms(next, 50);
      f = (can_frame){ .id = me, .len = 2, .data = { !gpio_get(PIN_BUTTON), count } };
      if (can_send(&f)) count++;
    }
    while (can_receive(&f)) {
      if (f.id == (me ^ 0x300) && f.len == 2) gpio_put(PIN_LED, f.data[0]);
      printf("%03lx [%d] %02x %02x\n", f.id, f.len, f.data[0], f.data[1]);
    }
    if (can_stopped()) { printf("CAN stopped\n"); sleep_ms(1000); }
  }
}
```

### [can.c](can.c)

```c
#include "can.h"
#include <string.h>
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "can.pio.h"

static PIO pio = pio0;
static const uint sm = 0;

static uint8_t box[8][128];                     // 届いたフレームの置き場。1 バイトに 1 ビット
static volatile uint box_in, box_out;
static uint8_t out[128];                        // 送るフレーム。1 バイトに 1 ビット
static volatile bool waiting;                   // 送りたいフレームがある

static enum { WAIT, IDLE, FRAME, TAIL, ERROR_FLAG, STOPPED } state = WAIT;
static int quiet, need = 11;                    // 続いた 1 の数と、必要な数
static int hold;                                // 失敗の多い人が、次に送り始めるのを待つビット数。受けることはできる
static uint8_t bit[128];                        // 受けたフレーム
static int n, total, run, last, sent = 1, tail, flag;
static uint32_t crc, recent;                    // recent = 最近の 32 ビット
static bool sending;
static int tx_errors, rx_errors;

static inline uint32_t crc_step(uint32_t c, int b) {
  c = c << 1 ^ ((c >> 14 ^ b) & 1 ? 0x4599 : 0);
  return c & 0x7fff;
}

static void __not_in_flash_func(wait_quiet)(int count) {
  state = WAIT; quiet = 0; need = count;
}

// まちがいを見つけた。0 を 6 個続けて送り、全員にこのフレームを捨ててもらう
static int __not_in_flash_func(fail)(bool count) {
  bool weak = tx_errors > 127 || rx_errors > 127;
  if (sending) { if (count || !weak) tx_errors += 8; }
  else if (rx_errors < 128) rx_errors++;
  weak = tx_errors > 127 || rx_errors > 127;
  if (tx_errors > 255) { state = STOPPED; return 1; }
  if (weak) { wait_quiet(16); hold = sending ? 8 : 0; return 1; }   // 失敗の多い人は、ほかの人の邪魔をしない
  state = ERROR_FLAG; flag = 6;
  return 0;
}

static void __not_in_flash_func(deliver)(void) {
  if (box_in - box_out >= 8) return;            // いっぱいなら捨てる
  memcpy(box[box_in & 7], bit, sizeof bit);     // 読み解くのは can_receive で
  __dmb();
  box_in++;
}

// 受けた 1 ビットを読み解き、次に送る 1 ビットを返す
static int __not_in_flash_func(on_bit)(int rx) {
  switch (state) {
  case WAIT:
    quiet = rx ? quiet + 1 : 0;
    if (quiet >= need) state = IDLE;
    return 1;

  case IDLE:
    if (rx) {
      if (!sent) { sending = true; return fail(true); }     // 0 を出したのに 1 だった
      if (hold) { hold--; return 1; }
      return !waiting;                          // 送りたければ、0 を出して始める
    }
    state = FRAME; sending = waiting && !hold; hold = 0;     // 0 が見えたら、フレームの始まり
    n = 1; bit[0] = 0; crc = 0; run = 1; last = 0; total = 128;
    return sending ? out[1] : 1;

  case FRAME:
    if (run == 5) {                             // 同じ値が 5 個続いたあとは、必ず逆のビット
      if (rx == last) return fail(true);
      last = rx; run = 1;
    } else {
      if (sending && rx != sent) {
        if (sent && n <= 12) sending = false;   // もっと優先度の高い人がいた。聞く側に回る
        else return fail(true);
      }
      run = rx == last ? run + 1 : 1; last = rx;
      bit[n++] = rx;
      crc = crc_step(crc, rx); recent = recent << 1 | rx;
      int h = bit[13] ? 39 : 19;
      if (n > 14 && n == h) {                   // 長さがわかった
        int d = recent & 15, r = bit[bit[13] ? 32 : 12];
        total = h + (r ? 0 : d > 8 ? 64 : d * 8) + 15;
      }
    }
    if (run == 5) return sending ? !last : 1;
    if (n == total) { state = TAIL; tail = 0; return 1; }
    return sending ? out[n] : 1;

  case TAIL:                                    // 区切り、返事、区切り、終わりの 1 が 7 個
    if (tail == 1) {
      if (sending && rx) return fail(false);    // だれも返事をくれない
    } else if (!rx && (tail < 9 || sending)) {    // 送る側は、最後の 1 ビットまで異議を聞く
      return fail(true);
    }
    tail++;
    if (tail == 1) return sending || crc;       // 正しく受けたら、返事の 0 を出す
    if (tail == 3 && crc && !sending) return fail(true);
    if (tail == 10) {
      if (sending) { waiting = false; if (tx_errors) tx_errors--; }
      else { deliver(); if (rx_errors) rx_errors--; }
      wait_quiet(2);
    }
    return 1;

  case ERROR_FLAG:
    if (--flag) return 0;
    wait_quiet(10); hold = sending && tx_errors > 127 ? 8 : 0;
    return 1;

  default:
    return 1;
  }
}

static void __not_in_flash_func(core1)(void) {
  pio_sm_put(pio, sm, 1);
  while (true) {
    sent = on_bit(pio_sm_get_blocking(pio, sm) & 1);
    pio_sm_put(pio, sm, sent);
  }
}

void can_start(uint pin_tx, uint pin_rx, uint bitrate) {
  pio_set_gpio_base(pio, pin_tx > 31 || pin_rx > 31 ? 16 : 0);        // GP32 以上も使えるようにする
  uint off = pio_add_program(pio, &can_bit_program);
  pio_sm_config c = can_bit_program_get_default_config(off);
  sm_config_set_out_pins(&c, pin_tx, 1);
  sm_config_set_in_pins(&c, pin_rx);
  sm_config_set_jmp_pin(&c, pin_rx);
  sm_config_set_out_shift(&c, true, true, 1);
  sm_config_set_in_shift(&c, false, true, 1);
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (bitrate * 40));
  pio_sm_set_pins_with_mask64(pio, sm, 1ull << pin_tx, 1ull << pin_tx);
  pio_gpio_init(pio, pin_tx);
  pio_gpio_init(pio, pin_rx);
  gpio_pull_up(pin_rx);
  pio_sm_set_consecutive_pindirs(pio, sm, pin_tx, 1, true);
  pio_sm_set_consecutive_pindirs(pio, sm, pin_rx, 1, false);
  pio_sm_init(pio, sm, off, &c);
  pio_sm_set_enabled(pio, sm, true);
  multicore_launch_core1(core1);
}

bool can_send(const can_frame *f) {
  if (waiting) return false;
  uint32_t head = (f->id & 0x7ff) << 7 | (uint32_t)f->remote << 6 | (f->len & 15), c = 0;
  int k = 0;
  for (int i = 18; i >= 0; i--) out[k++] = head >> i & 1;   // 始まりの 0、ID、種類、長さ
  if (!f->remote)
    for (int i = 0; i < f->len * 8; i++) out[k++] = f->data[i / 8] >> (7 - i % 8) & 1;
  for (int i = 0; i < k; i++) c = crc_step(c, out[i]);
  for (int i = 14; i >= 0; i--) out[k++] = c >> i & 1;
  __dmb();
  waiting = true;
  return true;
}

static uint32_t number(const uint8_t *b, int count) {
  uint32_t v = 0;
  while (count--) v = v << 1 | *b++;
  return v;
}

bool can_receive(can_frame *f) {
  if (box_in == box_out) return false;
  __dmb();
  const uint8_t *b = box[box_out & 7];
  f->ext = b[13];
  f->id = number(b + 1, 11);
  if (f->ext) f->id = f->id << 18 | number(b + 14, 18);
  f->remote = b[f->ext ? 32 : 12];
  b += f->ext ? 35 : 15;
  int d = number(b, 4);
  f->len = d > 8 ? 8 : d;
  for (int i = 0; i < 8; i++) f->data[i] = i < f->len && !f->remote ? number(b + 4 + i * 8, 8) : 0;
  __dmb();
  box_out++;
  return true;
}

bool can_stopped(void) { return state == STOPPED; }
```

<details>
<summary>can.h</summary>

```c
// CAN 2.0 の送受信。1 ビットごとの処理を、コア 1 が受け持つ
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint32_t id;              // 送るのは 11 ビットの ID だけ。受けるのは 29 ビットも
  bool ext, remote;
  uint8_t len, data[8];
} can_frame;

void can_start(unsigned pin_tx, unsigned pin_rx, unsigned bitrate);
bool can_send(const can_frame *f);      // 前の分をまだ送れていなければ false
bool can_receive(can_frame *f);         // 届いていなければ false
bool can_stopped(void);                 // 失敗が続いて、送受信をやめた
```

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(can C CXX ASM)
pico_sdk_init()

add_executable(can main.c can.c)
pico_generate_pio_header(can ${CMAKE_CURRENT_LIST_DIR}/can.pio)
target_link_libraries(can pico_stdlib pico_multicore hardware_pio hardware_clocks)
pico_add_extra_outputs(can)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/can -B build/can -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/can
```

`build/can/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、2 台のやり取り、3 台の競争、線の乱れからの送り直しを確かめています。</b> 別に作った検査用の送り手と解読器とも、正しく通じました。同じマイコンを載せた Pico 2 でも、1 つのチップの中に 2 台分を作り、線を乱す試験をしました（2027 年 1 月 1 日）。届いたデータの中身が壊れていたことは、1 度もありません。この試験で見つけた不具合 2 件は、修正してあります。本物の線と、市販の CAN 機器との通信は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>走る車や、動いている機械にはつながないでください。</b> 学ぶためのサンプルで、規格への適合試験は受けていません。まちがった信号は、事故につながるおそれがあります。
- <b>速さは 250 kbit/s までで確かめています。</b> 500 kbit/s では、考える時間が足りず、Pico 2 の試験でも通信できませんでした。
- <b>送れるのは、11 ビットの ID だけです。</b> 29 ビットの ID は、受け取ることだけできます。CAN FD には対応していません。
- <b>同じフレームが、2 回届くことがあります。</b> 最後の 1 ビットが乱れると、受けた側が正しく受け取っていても、送った側は送り直すからです。2 回届いても困らない内容にします。線がひどく乱れ続けると、抜けることもあります。
- <b>相手がいないと、送り続けます。</b> だれかが返事をするまで、同じフレームを送り直すのが CAN の決まりです。
- <b>失敗が続くと、自分から止まります。</b> 断線やショートのとき、ほかの人の邪魔をしないためです。もう一度使うには、RESET を押してください。

---

[サンプルの一覧へ戻る](../../README.md)
