# PIO で UART を増設

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/uart/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="4 個のマイコンから出た線が、RP2350Bボードの GP16 から GP19 につながり、ボードから 1 本の USB ケーブルが PC につながっている絵。PC の画面に、4 個のマイコンのログが並ぶ" width="420">

マイコンが 4 個載った基板の printf を、1 枚のボードでまとめて受けます。PC につなぐ USB ケーブルは 1 本です。

PC には、シリアルポートが 5 つ現れます。4 つは各マイコン専用、残りの 1 つは全部をまとめた時刻付きのログです。

絵はイメージです。電源の配線は省いています。

## マイコンが増えると、printf の行き先が足りない

printf は、いちばん手軽なデバッグの道具です。ところがマイコンが 4 個あると、USB シリアル変換器も 4 個、ケーブルも 4 本要ります。しかも、画面が別々なので「どちらが先に起きたか」が分かりません。

RP2350 が内蔵する UART は 2 つです。足りない分は PIO で作れます。受けた文字は、同じチップの内蔵 USB から PC へ送ります。

## まとめると、起きた順番が見える

ロボットの基板を例にした模擬画面です。モーター、センサー、無線、電源のマイコンが、それぞれ勝手に printf しています。ホームページ版では、電池を弱らせたときのログを見られます。

<img src="img/2_try.webp" alt="「まとめると、起きた順番が見える」の図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/uart/#try)

専用のポートだけを見ると、モーターが急に止まったことしか分かりません。まとめのポートなら、電圧の低下から始まり、センサーの再起動、モーターの停止と続いたことが、1 つの画面で読めます。

## 1 つのプログラムを、4 本で同時に使う

UART を受けるプログラムは 9 命令です。同じ命令を 4 個のステートマシンが別々に実行するので、4 本に増やしても命令メモリーは増えません。

- <b>1. PIO が受ける</b> ステートマシン 1 個が UART 1 本を担当します。文字の形に変えて、8 文字までためます。
- <b>2. CPU が配る</b> 届いた文字を専用のポートへ送ります。1 行たまったら、時刻と名前を付けてまとめにも送ります。
- <b>3. USB が見せる</b> シリアルポート 5 つを持つ「複合デバイス」として PC に名乗ります。

### どこまで増やせるか

|  |  |
|---|---|
| 受ける UART | PIO だけで 12 本。ステートマシン 12 個を全部使った場合です。 |
| PC に見せるポート | 7 つまで。1 つで送信用のエンドポイントを 2 個使い、RP2350 で自由に使えるのは 15 個です。 |
| この例で使う分 | PIO 1 ブロックだけ。PIO の残り 2 ブロックと、内蔵の UART 2 つは空いています。 |

8 本以上を受けるときは、専用のポートを減らして、まとめのポートに流します。

## 受信を動かしてみる

UART には、タイミングを知らせる線がありません。受け手は、線が下がった瞬間を合図に時間を数え、各ビットの真ん中を読みます。ホームページ版では、送り手の速さをずらして、どこまで正しく読めるかを試せます。

<img src="img/3_wave.webp" alt="UART の波形と、読み取る位置" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/uart/#wave)

### 1 ビットを 8 クロックで数える

PIO は通信速度の 8 倍で動きます。線が下がってから 12 クロック後が、最初のビットの真ん中です。あとは 8 クロックごとに読みます。文字が来るたびに数え直すので、少しの速さの違いはたまりません。命令を 1 クロックずつ追って計算すると、文字が続けて届くときでも、約 3 % のずれまで正しく読めます。

## 配線

各マイコンの TX を、GP16 から GP19 へ 1 本ずつつなぎます。RP2350Bボードでは、この 4 本が隣どうしに並んでいます。

<img src="img/4_wire.webp" alt="モーター、センサー、無線、電源の各マイコンの TX を GP16、GP17、GP18、GP19 へつなぎ、GND を共通にする。ボードの 59 番 D−、60 番 D+、61 番 GND を USB Type-C のコネクタへつなぐ" width="760">

### GND は必ずつなぐ

信号は GND を基準に読むので、GND がつながっていないと文字が化けます。信号は 3.3 V です。5 V で動くマイコンの TX は、3.3 V に変換してからつないでください。

### 電源と USB

ボードには 3.3 V が要ります（[最小の配線](https://www.one-light.jp/product/rp2350b/#start)）。USB の抵抗は実装済みなので、D+ と D− はコネクタへ直接つなげます。Type-C では、CC1 と CC2 をそれぞれ 5.1 kΩ で GND に落とします。

## プログラム

### ビルド

先に、pico-examples の [uart_rx.pio](https://github.com/raspberrypi/pico-examples/blob/master/pio/uart_rx/uart_rx.pio) をこのフォルダーに置きます。

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/uart -B build/uart -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/uart
```

`build/uart/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

### [main.c](main.c)

```c
// 4 個のマイコンの printf を PIO で受け、USB の 5 つのシリアルポートに出す
//   ポート 0〜3: 各マイコンの出力をそのまま
//   ポート 4   : 全部をまとめて、時刻と名前を付けて 1 行ずつ
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "tusb.h"
#include "uart_rx.pio.h"

#define UARTS     4        // 受ける本数 (PIO 1 ブロックで 4 本まで)
#define ALL       UARTS    // まとめポートの番号
#define FIRST_PIN 16       // GP16〜19 で受ける
#define BAUD      115200   // 起動したときの速さ

static const char *const name[UARTS] = { "MOTOR", "SENSOR", "RADIO", "POWER" };
static struct { uint64_t t; uint len; char text[120]; } line[UARTS];

// たまった 1 行を、まとめポートへ
static void put_line(uint ch) {
  char out[160];
  uint32_t ms = (uint32_t)(line[ch].t / 1000);
  int n = snprintf(out, sizeof out, "[%5lu.%03lu] %-6s | %.*s\r\n",
                   (unsigned long)(ms / 1000), (unsigned long)(ms % 1000),
                   name[ch], (int)line[ch].len, line[ch].text);
  if (tud_cdc_n_write_available(ALL) >= (uint32_t)n) tud_cdc_n_write(ALL, out, n);
  line[ch].len = 0;
}

// 1 文字届いた
static void on_byte(uint ch, char c) {
  tud_cdc_n_write(ch, &c, 1);                      // 専用のポートへ
  if (line[ch].len == 0) line[ch].t = time_us_64(); // 行の最初の時刻
  if (c != '\r' && c != '\n') line[ch].text[line[ch].len++] = c;
  if (line[ch].len && (c == '\n' || line[ch].len == sizeof line[ch].text)) put_line(ch);
}

int main(void) {
  uint offset = pio_add_program(pio0, &uart_rx_program);  // プログラムは 1 つを 4 本で共用
  for (uint ch = 0; ch < UARTS; ch++) {
    pio_sm_claim(pio0, ch);
    uart_rx_program_init(pio0, ch, offset, FIRST_PIN + ch, BAUD);
  }
  tud_init(0);
  while (true) {
    tud_task();
    for (uint ch = 0; ch < UARTS; ch++)
      while (!pio_sm_is_rx_fifo_empty(pio0, ch))
        on_byte(ch, uart_rx_program_getc(pio0, ch));
    for (uint p = 0; p <= ALL; p++) tud_cdc_n_write_flush(p);
  }
}

// PC のターミナルで速さを変えたら、PIO の速さも合わせる
void tud_cdc_line_coding_cb(uint8_t port, cdc_line_coding_t const *cfg) {
  if (port < UARTS && cfg->bit_rate >= 300 && cfg->bit_rate <= 3000000)
    pio_sm_set_clkdiv(pio0, port, (float)clock_get_hz(clk_sys) / (8.0f * cfg->bit_rate));
}

// PC がポートを開いたら、名前を出す
void tud_cdc_line_state_cb(uint8_t port, bool dtr, bool rts) {
  (void)rts;
  if (!dtr) return;
  char s[32];
  int n = snprintf(s, sizeof s, "--- %s ---\r\n", port < UARTS ? name[port] : "ALL");
  tud_cdc_n_write(port, s, n);
}
```

PC は、つながった機器に「何ができるか」を尋ねます。このファイルがその答えです。シリアルポート 1 つ分の説明を 5 回並べると、5 つのポートになります。

<details>
<summary>usb_descriptors.c（複合デバイスの名乗り方）</summary>

```c
// シリアルポート 5 つの複合デバイス
#include "pico/unique_id.h"
#include "tusb.h"

static const tusb_desc_device_t device = {
  .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE,
  .bcdUSB = 0x0200,
  .bDeviceClass = TUSB_CLASS_MISC,           // この 3 行で「複合デバイス」と伝える
  .bDeviceSubClass = MISC_SUBCLASS_COMMON,
  .bDeviceProtocol = MISC_PROTOCOL_IAD,
  .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
  .idVendor = 0xCafe, .idProduct = 0x4005,   // 試作用の仮の番号。製品には自分の番号を使う
  .bcdDevice = 0x0100,
  .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1
};

// ポート 1 つ = インターフェース 2 個 + エンドポイント 3 個
#define PORT(n) TUD_CDC_DESCRIPTOR(2*(n), 4+(n), 0x81+2*(n), 8, 0x02+2*(n), 0x82+2*(n), 64)
#define TOTAL   (TUD_CONFIG_DESC_LEN + CFG_TUD_CDC * TUD_CDC_DESC_LEN)

static const uint8_t config[] = {
  TUD_CONFIG_DESCRIPTOR(1, 2 * CFG_TUD_CDC, 0, TOTAL, 0, 100),
  PORT(0), PORT(1), PORT(2), PORT(3), PORT(4)
};
TU_VERIFY_STATIC(sizeof config == TOTAL, "ポートの数が合わない");

static const char *const text[] = {
  "", "RP2350B Board", "4ch UART to USB", "", "MOTOR", "SENSOR", "RADIO", "POWER", "ALL"
};

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) { (void)index; return config; }

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
  static uint16_t out[33];
  char id[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
  (void)lang;
  if (index >= TU_ARRAY_SIZE(text)) return NULL;
  uint n = 0;
  if (index == 0) out[++n] = 0x0409;
  else {
    const char *s = text[index];
    if (index == 3) { pico_get_unique_board_id_string(id, sizeof id); s = id; }
    while (s[n] && n < 32) { out[n + 1] = s[n]; n++; }
  }
  out[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2 * n + 2));
  return out;
}
```

</details>

<details>
<summary>tusb_config.h</summary>

```c
#pragma once
#define CFG_TUSB_OS             OPT_OS_PICO
#define CFG_TUD_ENABLED         1
#define CFG_TUD_ENDPOINT0_SIZE  64
#define CFG_TUD_CDC             5      // シリアルポートの数
#define CFG_TUD_CDC_RX_BUFSIZE  64
#define CFG_TUD_CDC_TX_BUFSIZE  1024
```

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(uart_hub C CXX ASM)
pico_sdk_init()

add_executable(uart_hub main.c usb_descriptors.c)
pico_generate_pio_header(uart_hub ${CMAKE_CURRENT_LIST_DIR}/uart_rx.pio)
target_include_directories(uart_hub PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(uart_hub pico_stdlib pico_unique_id hardware_pio tinyusb_device)
pico_add_extra_outputs(uart_hub)
```

</details>

### PC での見え方

Windows 10 以降、macOS、Linux では、ドライバーを入れずに使えます。Tera Term などで開くと、最初に `--- MOTOR ---` のように名前が出るので、どのポートか分かります。ターミナルで通信速度を変えると、そのポートの PIO の速さも変わります。

<b>この例は、RP2350Bボードの設定でビルドし、ログをまとめる処理と USB の説明データを PC 上の模擬実行で確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>時刻は、行の最初の文字を受け取った時刻です。</b> まとめのログに並ぶのは、行が終わった順です。長い行と短い行が重なると、時刻が少し前後することがあります。
- <b>読めるのは 8N1 の信号です。</b> データ 8 ビット、パリティなし、ストップ 1 ビットの、printf でいちばん多い形です。
- <b>速い UART では、DMA を使います。</b> PIO がためられるのは 8 文字です。115200 bps なら約 0.7 ミリ秒の余裕がありますが、1 Mbps では 80 マイクロ秒しかありません。
- <b>PC から送り返すには、送信側も追加します。</b> uart\_tx.pio は 4 命令で、1 本につきステートマシンを 1 個使います。
- <b>USB の番号は、試作用の仮のものです。</b> 製品にするときは、ご自分のベンダー ID とプロダクト ID に替えてください。

### 波形を実際に見るなら

ワンライトの [OL-SCOPE](https://www.one-light.jp/product/olscope/)（発売準備中）は、ブラウザで使うオシロスコープ兼ロジックアナライザです。UART の波形を見て、文字に読み解けます。

---

[サンプルの一覧へ戻る](../../README.md)
