# PIO で SD カードを高速に

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/sd/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードの GP2 から GP7 の 6 本が、microSD カードの端子につながっている絵。左下の画面で、線が 4 本のときと 1 本のときの読み込みの進み方を比べている" width="420">

SD カードには、データの線を 4 本使う「4 ビットモード」があります。PIO でこの信号を作ると、同じクロックなら、1 本で送る SPI の 4 倍の速さになります。

クロックは 37.5 MHz。計算上は、1 秒に約 18 MB を読めます。

絵はイメージです。電源と GND の配線、抵抗は省いています。

## SPI でも読める。でも、線は 1 本だけ

マイコンで SD カードを使うときは、SPI でつなぐのが手軽です。ただし、データは片道 1 本の線を 1 ビットずつ通ります。カードの側には、データの線が 4 本用意されています。

4 本を使うには、普通は SD カード専用の回路を持つマイコンを選びます。RP2350 にその回路はありません。代わりに、PIO で作ります。

## 64 MB を読んで、くらべる

同じ 37.5 MHz のクロックで、線が 4 本のときと 1 本のときをくらべます。図は、読み始めてから 2.7 秒後の様子です。ホームページ版では、計算した速さで、実際と同じ時間をかけて進みます。

<img src="img/2_try.webp" alt="「64 MB を読んで、くらべる」の図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/sd/#try)

データに付く誤り検出の符号と、区切りの分を引いた速さです。カードの待ち時間は入れていません。

## 30 命令で、SD カードの回路になる

PIO のプログラムは 3 つ、合わせて 30 命令です。1 ブロックの 32 命令に収まり、ステートマシンは 2 個で足ります。

- <b>1. 命令を送る（12 命令）</b> 「何番から読む」のような 48 ビットの命令を CMD の線で送り、返事を受けます。
- <b>2. データを読む（5 命令）</b> 始まりの合図を待ち、1 クロックごとに 4 本をまとめて読みます。
- <b>3. データを書く（13 命令）</b> 4 本に出したあと、「届いた」の返事と、書き終わりを待ちます。

### クロックも PIO が作る

データの置き場がいっぱいになると、PIO は次の命令で止まります。クロックも一緒に止まるので、カードは続きを送らずに待ちます。データを運ぶのは DMA です。

### CPU の仕事は、誤りの確認

512 バイトごとに、4 本の線それぞれに CRC16 という符号が付きます。CPU は、次の 512 バイトが届くのを待つ間に、今の分を確かめます。4 本分をまとめて計算するので、受信を待たせません。

## いつ読むかで、速さの限界が決まる

カードは、CLK が上がったのを見てから次のデータを出します。規格では、出るまでに最大 14 ナノ秒（ns）かかります。ここに配線などの分を足したものが、下の「遅れ」です。灰色は、値がまだ定まらない時間です。読む瞬間の丸が灰色に入ると、正しく読めません。

<img src="img/3_wave.webp" alt="CLK と DAT0 から DAT3 の波形と、読み取る瞬間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/sd/#wave)

### 次に CLK を上げる、その瞬間に読む

CLK の 1 周期は 26.7 ns です。カードの 14 ns に、マイコンの出入り口と配線の遅れが加わります。そこで、いちばん長く待てる「次に CLK を上げる瞬間」に読みます。

RP2350 の入力には、信号を安全に受けるための同期回路があり、2 サイクル（13.3 ns）前の値が届きます。ふだんは通すべき回路ですが、これでは間に合いません。このプログラムでは、SD カードの 6 本だけ通さない設定にしています。

## 配線

GP2 から GP7 の 6 本を使います。CLK と CMD はどのピンでもよく、DAT0 から DAT3 は続きの 4 本にします。

<img src="img/4_wire.webp" alt="ボードの 5 番 GP2 を CLK、6 番 GP3 を CMD、7 番から 10 番の GP4 から GP7 を DAT0 から DAT3 へつなぐ。2 番 3V3 を VDD、1 番 GND を VSS へつなぐ。CMD と DAT0 から DAT3 は 10 kΩ で 3.3 V につなぎ、VDD と VSS の間に 10 µF と 0.1 µF を入れる" width="760">

### 線は短く

37.5 MHz の信号なので、長いジャンパー線では波形が乱れます。できれば数 cm までにして、GND も近くを通します。CLK には 33 Ω を、マイコンの近くに入れます。

### プルアップと電源

CMD と DAT0〜3 は、10 kΩ で 3.3 V につなぎます。カードは書き込み中に大きな電流を使うので、10 µF と 0.1 µF をソケットのすぐ近くに置きます。

## プログラム

PIO の中心部分です。`side 1` で CLK が上がり、`side 0` で下がります。1 クロックは 4 サイクルです。

### [sd4.pio](sd4.pio)

```asm
; SD カードの 4 ビットモード。1 クロック = 4 サイクル (150 MHz なら 37.5 MHz)
; CLK は side で動かす。FIFO が空や満杯になると、CLK ごと止まって待つ

.program sd_cmd              ; コマンドを送り、返事を受ける
.side_set 1
.wrap_target
top:
    out x, 16       side 0      ; 送るビット数 - 1。次のコマンドをここで待つ
    out y, 16       side 0      ; 返事のビット数 (0 = 返事なし)
    set pindirs, 1  side 0
send:
    out pins, 1     side 0 [1]
    jmp x-- send    side 1 [1]
    set pindirs, 0  side 0 [1]
    jmp !y top      side 1 [1]
wait_rsp:
    nop             side 0 [1]
    jmp pin wait_rsp side 1 [1] ; CMD が 0 になるまで待つ
    in null, 1      side 0 [1]  ; 今の 0 を 1 ビット目にする
bits:
    in pins, 1      side 1 [1]
    jmp y-- bits    side 0 [1]
.wrap

.program sd_read             ; データを読む
.side_set 1
.wrap_target
start:
    mov x, y        side 0 [1]  ; 1 ブロックの長さ
    jmp pin start   side 1 [1]  ; DAT0 が 0 になるまで待つ
    nop             side 0 [1]
data:
    in pins, 4      side 1 [1]  ; CLK を上げる瞬間に、4 本まとめて読む
    jmp x-- data    side 0 [1]
.wrap

.program sd_write            ; データを書く
.side_set 1
go:
    mov x, y        side 0 [1]
    set pindirs, 15 side 1 [1]
public data:
    out pins, 4     side 0 [1]  ; CLK を下げるときに、4 本まとめて出す
    jmp x-- data    side 1 [1]
    set pindirs, 0  side 0 [1]  ; 線をカードに渡す
    out null, 28    side 1 [1]  ; 使わなかった残りを捨てる
wait_st:
    nop             side 0 [1]
    jmp pin wait_st side 1 [1]
    set x, 7        side 0 [1]
reply:
    in pins, 1      side 1 [1]  ; 「正しく届いた」の返事
    jmp x-- reply   side 0 [1]
busy:
    jmp pin go      side 1 [1]  ; 書き終わると DAT0 が 1 に戻る
    jmp busy        side 0 [1]
```

最初は 400 kHz で話しかけ、4 ビットモードと High Speed に切り替えてから速くします。

<details>
<summary>sd4.c（初期化、読み、書き）</summary>

```c
// SD カードの 4 ビットモードを PIO と DMA で動かす
#include "sd4.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "sd4.pio.h"

#define PIO_SD  pio0
enum { SM_CMD, SM_DAT };            // この PIO のステートマシンを 2 個使う

uint32_t sd_clock_hz;
static uint off_cmd, off_rd, off_wr;
static int dma_data, dma_crc;
static uint32_t rca, addr_shift;
static float clkdiv;

// ---- ステートマシンの用意 ----
static void sm_setup(uint sm, uint off, pio_sm_config c, uint pin, uint count) {
  sm_config_set_sideset_pins(&c, SD_CLK);
  sm_config_set_out_pins(&c, pin, count);
  sm_config_set_set_pins(&c, pin, count);
  sm_config_set_in_pins(&c, pin);
  sm_config_set_jmp_pin(&c, pin);
  sm_config_set_clkdiv(&c, clkdiv);
  pio_sm_init(PIO_SD, sm, off, &c);
  pio_sm_exec(PIO_SD, sm, pio_encode_set(pio_pins, (1u << count) - 1));
  pio_sm_exec(PIO_SD, sm, pio_encode_set(pio_pindirs, 0));
}

static void setup_cmd(void) {
  pio_sm_config c = sd_cmd_program_get_default_config(off_cmd);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_in_shift(&c, false, true, 8);
  pio_sm_set_enabled(PIO_SD, SM_CMD, false);
  sm_setup(SM_CMD, off_cmd, c, SD_CMD, 1);
}

// nibbles = 1 ブロックで動かす 4 ビットの個数
static void setup_dat(bool write, uint nibbles) {
  uint off = write ? off_wr : off_rd;
  pio_sm_config c = write ? sd_write_program_get_default_config(off) : sd_read_program_get_default_config(off);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_in_shift(&c, false, true, write ? 8 : 32);
  sm_setup(SM_DAT, off, c, SD_DAT0, 4);
  pio_sm_put(PIO_SD, SM_DAT, nibbles - 1);
  pio_sm_exec_wait_blocking(PIO_SD, SM_DAT, pio_encode_out(pio_y, 32));
}

static void set_clock(float div) {
  clkdiv = div;
  sd_clock_hz = (uint32_t)(clock_get_hz(clk_sys) / 4 / div);
  setup_cmd();
}

// ---- 誤り検出 ----
static uint8_t crc7(const uint8_t *p, int n) {
  uint8_t c = 0;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = c & 0x80 ? (c << 1) ^ 0x12 : c << 1;
  }
  return c | 1;
}

// DAT0〜3 の 4 本分の CRC16 を、32 ビット (各線 8 ビット) ずつまとめて計算する
static uint64_t __not_in_flash_func(crc16x4)(const uint32_t *p, int words) {
  uint64_t c = 0;
  while (words--) {
    uint32_t d = __builtin_bswap32(*p++) ^ (uint32_t)(c >> 32);
    d ^= d >> 16;
    c = (c << 32) ^ d ^ ((uint64_t)d << 20) ^ ((uint64_t)d << 48);
  }
  return c;
}

// ---- コマンド ----
// len = 返事のバイト数 (0、6、17)。r に返事が入る
static bool command(uint cmd, uint32_t arg, int len, uint8_t *r) {
  uint8_t b[5] = { 0x40 | cmd, arg >> 24, arg >> 16, arg >> 8, arg };
  pio_sm_put(PIO_SD, SM_CMD, 63u << 16 | (len ? len * 8 - 2 : 0));
  pio_sm_put(PIO_SD, SM_CMD, 0xffff0000u | b[0] << 8 | b[1]);
  pio_sm_put(PIO_SD, SM_CMD, (uint32_t)b[2] << 24 | b[3] << 16 | b[4] << 8 | crc7(b, 5));
  pio_sm_set_enabled(PIO_SD, SM_CMD, true);
  bool ok = true;
  absolute_time_t limit = make_timeout_time_ms(10);
  for (int i = 0; i < len && ok; ) {
    if (!pio_sm_is_rx_fifo_empty(PIO_SD, SM_CMD)) r[i++] = pio_sm_get(PIO_SD, SM_CMD);
    else if (time_reached(limit)) ok = false;
  }
  if (!len) sleep_us(300);
  if (!ok) { setup_cmd(); return false; }
  pio_sm_set_enabled(PIO_SD, SM_CMD, false);
  return true;
}

// 48 ビットの返事。中身の 32 ビットを out に入れる
static bool command48(uint cmd, uint32_t arg, uint32_t *out) {
  uint8_t r[6];
  if (!command(cmd, arg, 6, r)) return false;
  if (cmd != 41 && r[5] != crc7(r, 5)) return false;
  if (out) *out = (uint32_t)r[1] << 24 | r[2] << 16 | r[3] << 8 | r[4];
  return true;
}
static bool app_command(uint cmd, uint32_t arg, uint32_t *out) {
  return command48(55, rca, NULL) && command48(cmd, arg, out);
}

// カードが次の命令を受けられるまで待つ
static bool wait_ready(void) {
  absolute_time_t limit = make_timeout_time_ms(1000);
  uint32_t st;
  do {
    if (command48(13, rca, &st) && (st >> 8 & 0x1f) == (1 | 4 << 1)) return true;
  } while (!time_reached(limit));
  return false;
}

// ---- データ ----
// data を運び終わると、続けて crc を運ぶ
static void start_dma(bool write, const void *data, uint words, uint32_t *crc) {
  for (int k = 1; k >= 0; k--) {
    int ch = k ? dma_crc : dma_data;
    dma_channel_config c = dma_channel_get_default_config(ch);
    channel_config_set_bswap(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(PIO_SD, SM_DAT, write));
    channel_config_set_read_increment(&c, write);
    channel_config_set_write_increment(&c, !write);
    channel_config_set_high_priority(&c, true);
    if (!k) channel_config_set_chain_to(&c, dma_crc);
    void *mem = k ? crc : (void *)data;
    uint n = k ? (write ? 3 : 2) : words;
    if (write) dma_channel_configure(ch, &c, &PIO_SD->txf[SM_DAT], mem, n, !k);
    else       dma_channel_configure(ch, &c, mem, &PIO_SD->rxf[SM_DAT], n, !k);
  }
}

static bool wait_until_read(void) {
  absolute_time_t limit = make_timeout_time_ms(500);
  while (dma_channel_is_busy(dma_data) || dma_channel_is_busy(dma_crc))
    if (time_reached(limit)) {
      dma_channel_abort(dma_data);
      dma_channel_abort(dma_crc);
      return false;
    }
  return true;
}

static bool crc_ok(const uint32_t *data, int words, const uint32_t *crc) {
  uint64_t got = (uint64_t)__builtin_bswap32(crc[0]) << 32 | __builtin_bswap32(crc[1]);
  return crc16x4(data, words) == got;
}

bool sd_read(uint32_t block, void *buf, uint32_t n) {
  static uint32_t crc[2][3];
  uint32_t *p = buf;
  if (!n) return true;
  setup_dat(false, 1024 + 16);
  start_dma(false, p, 128, crc[0]);
  bool ok = command48(18, block << addr_shift, NULL);
  if (ok) pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  for (uint32_t i = 0; i < n && ok; i++) {
    ok = wait_until_read();
    // 次のブロックを受けながら、今のブロックを確かめる
    if (ok && i + 1 < n) start_dma(false, p + 128 * (i + 1), 128, crc[(i + 1) & 1]);
    if (ok) ok = crc_ok(p + 128 * i, 128, crc[i & 1]);
  }
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  dma_channel_abort(dma_data);
  dma_channel_abort(dma_crc);
  command48(12, 0, NULL);
  return wait_ready() && ok;
}

static void put_crc(uint32_t *out, const uint32_t *data) {
  uint64_t c = crc16x4(data, 128);
  out[0] = __builtin_bswap32(c >> 32);
  out[1] = __builtin_bswap32((uint32_t)c);
  out[2] = 0xffffffff;                      // 終わりの印
}

bool sd_write(uint32_t block, const void *buf, uint32_t n) {
  static uint32_t crc[2][3];
  const uint32_t *p = buf;
  if (!n) return true;
  put_crc(crc[0], p);
  if (!command48(25, block << addr_shift, NULL)) return false;
  setup_dat(true, 1 + 7 + 1024 + 16 + 1);
  pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  bool ok = true;
  absolute_time_t limit;
  for (uint32_t i = 0; i < n && ok; i++) {
    pio_sm_put(PIO_SD, SM_DAT, 0xfffffff0);  // 始まりの印
    start_dma(true, p + 128 * i, 128, crc[i & 1]);
    // 送っている間に、次のブロックの CRC を計算しておく
    if (i + 1 < n) put_crc(crc[(i + 1) & 1], p + 128 * (i + 1));
    limit = make_timeout_time_ms(1000);
    while (pio_sm_is_rx_fifo_empty(PIO_SD, SM_DAT) && ok) ok = !time_reached(limit);
    if (ok) ok = pio_sm_get(PIO_SD, SM_DAT) >> 4 == 5;   // 010 + 終わりの 1
  }
  // 最後のブロックを書き終わるまで待つ
  limit = make_timeout_time_ms(1000);
  while (ok && pio_sm_get_pc(PIO_SD, SM_DAT) != off_wr + sd_write_offset_data) ok = !time_reached(limit);
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  dma_channel_abort(dma_data);
  dma_channel_abort(dma_crc);
  pio_sm_exec(PIO_SD, SM_DAT, pio_encode_set(pio_pindirs, 0));
  command48(12, 0, NULL);
  return wait_ready() && ok;
}

// ---- 初期化 ----
bool sd_init(void) {
  static bool once;
  if (!once) {
    once = true;
    pio_set_gpio_base(PIO_SD, SD_DAT0 + 3 > 31 ? 16 : 0);   // GP32 以上も使えるようにする
    pio_sm_claim(PIO_SD, SM_CMD);
    pio_sm_claim(PIO_SD, SM_DAT);
    off_cmd = pio_add_program(PIO_SD, &sd_cmd_program);
    off_rd = pio_add_program(PIO_SD, &sd_read_program);
    off_wr = pio_add_program(PIO_SD, &sd_write_program);
    dma_data = dma_claim_unused_channel(true);
    dma_crc = dma_claim_unused_channel(true);
    const uint pins[] = { SD_CLK, SD_CMD, SD_DAT0, SD_DAT0 + 1, SD_DAT0 + 2, SD_DAT0 + 3 };
    for (int i = 0; i < 6; i++) {
      pio_gpio_init(PIO_SD, pins[i]);
      gpio_pull_up(pins[i]);
      // 入力の同期回路は 2 サイクル遅れる。37.5 MHz では間に合わないので通さない
      hw_set_bits(&PIO_SD->input_sync_bypass, 1u << (pins[i] - pio_get_gpio_base(PIO_SD)));
    }
    gpio_set_drive_strength(SD_CLK, GPIO_DRIVE_STRENGTH_8MA);
  }
  // 最初は 400 kHz 以下
  rca = 0;
  set_clock(clock_get_hz(clk_sys) / 4 / 400000.0f);
  setup_dat(false, 128 + 16);
  pio_sm_set_consecutive_pindirs(PIO_SD, SM_CMD, SD_CLK, 1, true);
  sleep_ms(2);
  pio_sm_put(PIO_SD, SM_CMD, 95u << 16);      // 電源を入れたあとの空のクロック
  for (int i = 0; i < 3; i++) pio_sm_put(PIO_SD, SM_CMD, 0xffffffff);
  pio_sm_set_enabled(PIO_SD, SM_CMD, true);
  sleep_us(400);

  uint32_t v;
  uint8_t cid[17];
  command(0, 0, 0, NULL);
  if (!command48(8, 0x1aa, &v) || (v & 0xfff) != 0x1aa) return false;
  absolute_time_t limit = make_timeout_time_ms(1000);
  do {
    if (!app_command(41, 0x40300000, &v) || time_reached(limit)) return false;
  } while (!(v >> 31));
  addr_shift = v >> 30 & 1 ? 0 : 9;           // 2 GB 以下のカードは、バイトで数える
  if (!command(2, 0, 17, cid) || !command48(3, 0, &v)) return false;
  rca = v & 0xffff0000;
  if (!command48(7, rca, NULL) || !app_command(6, 2, NULL)) return false;   // 4 ビットにする

  // High Speed (最大 50 MHz) に切り替える。返事は 64 バイトのデータで届く
  static uint32_t sw[16], crc[3];
  start_dma(false, sw, 16, crc);
  if (!command48(6, 0x80fffff1, NULL)) return false;
  pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  bool ok = wait_until_read() && crc_ok(sw, 16, crc);
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  if (!ok || !wait_ready()) return false;
  bool high_speed = (((uint8_t *)sw)[16] & 15) == 1;
  uint32_t max_hz = high_speed ? 50000000 : 25000000;
  uint32_t div = (clock_get_hz(clk_sys) / 4 + max_hz - 1) / max_hz;
  set_clock(div);
  return true;
}
```

</details>

<details>
<summary>sd4.h</summary>

```c
#pragma once
#include <stdbool.h>
#include <stdint.h>

// CLK と CMD は好きなピン、DAT0〜3 は続きの 4 本
#define SD_CLK   2
#define SD_CMD   3
#define SD_DAT0  4

bool sd_init(void);                                        // カードを使えるようにする
bool sd_read(uint32_t block, void *buf, uint32_t n);        // 512 バイト × n を読む
bool sd_write(uint32_t block, const void *buf, uint32_t n); // 512 バイト × n を書く
extern uint32_t sd_clock_hz;                               // 今の CLK の速さ
```

</details>

<details>
<summary>main.c（速さを測る）</summary>

```c
// SD カードを 4 ビットモードで読み書きして、速さを測る
#include <stdio.h>
#include "pico/stdlib.h"
#include "sd4.h"

#define BLOCKS 128                          // 1 回に 64 KB
#define LOOPS  128                          // 合わせて 8 MB
static uint32_t buf[BLOCKS * 128];

int main(void) {
  stdio_init_all();
  while (true) {
    printf("カードを入れて、r (読む) か w (読んで同じ内容を書く) を押してください\n");
    int c = getchar();
    if (c != 'r' && c != 'w') continue;
    if (!sd_init()) { printf("カードを使えません\n"); continue; }
    printf("CLK %.1f MHz\n", sd_clock_hz / 1e6);

    uint64_t t_read = 0, t_write = 0;
    bool ok = true;
    for (int i = 0; i < LOOPS && ok; i++) {
      uint64_t t = time_us_64();
      ok = sd_read(i * BLOCKS, buf, BLOCKS);
      t_read += time_us_64() - t;
      if (ok && c == 'w') {
        t = time_us_64();
        ok = sd_write(i * BLOCKS, buf, BLOCKS);
        t_write += time_us_64() - t;
      }
    }
    if (!ok) { printf("途中で失敗しました\n"); continue; }
    double bytes = 512.0 * BLOCKS * LOOPS;
    printf("読む %.1f MB/s\n", bytes / t_read);
    if (c == 'w') printf("書く %.1f MB/s\n", bytes / t_write);
  }
}
```

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(sd4 C CXX ASM)
pico_sdk_init()

add_executable(sd4 main.c sd4.c)
pico_generate_pio_header(sd4 ${CMAKE_CURRENT_LIST_DIR}/sd4.pio)
target_link_libraries(sd4 pico_stdlib hardware_pio hardware_dma hardware_clocks)
pico_enable_stdio_usb(sd4 1)
pico_enable_stdio_uart(sd4 0)
pico_add_extra_outputs(sd4)
```

</details>

### ビルドと使い方

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/sd -B build/sd -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/sd
```

`build/sd/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

1. ボードを USB で PC につなぎ、シリアルのターミナルを開きます。
2. `r` で読む速さ、`w` で読み書きの速さを測ります。

<b>この例は、ビルドしたプログラムを PC 上の模擬実行で動かし、カードの模型を相手に読み書きを確かめています。</b> いちばん遅い応答、古いカード、データの誤り、カードなしも試しました。実機での動作と速さは、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>試すときは、消えてもよいカードを使います。</b> `w` は読んだ内容を同じ場所に書き戻します。途中で電源が切れると、カードの中身が壊れることがあります。
- <b>書く速さは、カードで大きく変わります。</b> カードが中で書き終わるのを待つためです。1 回に書く量を増やすと、待つ回数が減ります。
- <b>「100 MB/s」のカードでも、この方法では約 18 MB/s までです。</b> それ以上の UHS-I の速さには、1.8 V の信号と、もっと速いクロックが要ります。
- <b>ファイルとして使うには、FatFs などと組み合わせます。</b> この例は、512 バイトの区画を番号で読み書きする部分だけです。
- <b>できあがったライブラリもあります。</b> Arduino なら [SdFat](https://github.com/greiman/SdFat) が、PIO の 4 ビットモードに対応しています。作者は Pico で、読み 15.6 MB/s、書き 15.0 MB/s と公表しています。

---

[サンプルの一覧へ戻る](../../README.md)
