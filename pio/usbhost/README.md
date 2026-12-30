# PIO で USB ホスト

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="USB キーボードのケーブルが、RP2350Bボードの GP8 と GP9 のピンにつながっている絵。キーを打つと、文字が画面に出る" width="420">

GPIO を 2 本使うだけで、USB キーボードをマイコンに直接つなげます。USB の信号は、PIO のプログラムが作ります。

内蔵の USB は空いたままなので、パソコンとの接続にも同時に使えます。

絵はイメージです。USB 機器に渡す 5 V の配線は省いています。

## USB の口を、プログラムで増やす

RP2350 が内蔵する USB は 1 つだけで、機器になるか、機器をつなぐ側（ホスト）になるかの、どちらか片方です。パソコンにつなぎながらキーボードも読みたいときは、口が足りません。

そこで PIO を使います。PIO は、CPU とは別に動く小さな入出力用のプロセッサです。使える命令は 9 種類だけですが、1 命令をちょうど 1 クロックで実行するので、信号のタイミングを正確に作れます。この PIO に USB の信号を送り受けさせるのが、オープンソースのライブラリ [Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB) です。

### キー配列の変換器

PIO 側にキーボードを、内蔵 USB 側にパソコンをつなぎ、間でキーを入れ替えます。

### ゲームパッドで操縦

市販の USB ゲームパッドを、ロボットや装置の操作に使います。

### USB メモリに記録

測定したデータを、そのままパソコンで開けるファイルにして残します。

## 3 つのステートマシンで分担する

つなぐのは 12 Mbps のフルスピードです。1 ビットは約 83 ns しかなく、120 MHz で動く CPU では 10 クロック分です。CPU だけでビットを追い続けるのは厳しいので、PIO のステートマシン 3 個に任せます。

- <b>1. 送信</b> D+ と D− を同時に切り替えます。48 MHz で動き、1 ビットを 4 クロックで送ります。
- <b>2. 受信のタイミング取り</b> 96 MHz で信号の変わり目を見張り、そのたびに時計を合わせ直します。パケットの終わりも見つけます。
- <b>3. 受信の解読</b> 2 番の合図で線を読み、0 と 1 に戻します。余分に挟まれたビットも、ここで捨てます。
- <b>CPU</b> 送る順番、誤り検査の計算、つながった機器とのやり取りを受け持ちます。

### 命令は、合わせてちょうど 32 個

PIO の 1 ブロックに入る命令は 32 個までです。3 つのプログラムを合わせると、すき間なく収まります。

<img src="img/2_how.webp" alt="命令メモリー 32 個の内訳。送信 5、タイミング取り 17、解読 10" width="748">

- 送信 5
- タイミング取り 17
- 解読 10

RP2350 の PIO は 3 ブロックあります。USB ホストに 1 つ使っても、2 ブロックとステートマシン 8 個が丸ごと残ります。

## 波形を動かしてみる

送信のプログラムは、たった 5 命令です。ホームページ版では、送りたいパケットを選んで、線の動きと、そのとき実行している命令を見比べられます。

<img src="img/3_wave.webp" alt="USB の波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/#wave)

### データが「次に飛ぶ番地」になっている

ふつうの送信プログラムは、データを読んで、0 か 1 かを調べてから線を動かします。ここではその判断をなくしました。CPU が先に、データを「次に実行する命令の番地」へ変えておきます。PIO は `out pc, 2` で 2 ビットを取り出し、その番地へ飛ぶだけです。飛んだ先の命令が、線の形を決めています。

USB では、0 を送るときに線を反転させ、1 のときはそのままにします。1 が 6 個続いたら、受け手が時計を合わせられるように、0 を 1 つ挟みます。ホームページ版で「1 が続くデータ」を選ぶと、挟まれた 0 が見えます。

## 配線

RP2350Bボードでは、GP8 と GP9 が隣どうしに並んでいます。ここを USB Type-A のコネクタにつなぐ例です。

<img src="img/4_wire.webp" alt="GP8 は 22 オームを通して D+ へ、GP9 は 22 オームを通して D− へつなぐ。D+ と D− はそれぞれ 15 キロオームで GND に落とす。VBUS には外部の 5 V を、電流制限を通してつなぐ" width="760">

### 5 V は別に用意する

USB 機器は 5 V で動きます。ボードには 5 V の回路がないので、外の電源からコネクタへつないでください。過電流に備えて、電流制限スイッチを入れます。5 V がボードの 3V3 や GPIO に触れないようにしてください。

### 抵抗は外に付ける

ボード上の 27 Ω の抵抗は、内蔵 USB の D+ と D− 専用です。GP8 と GP9 には入っていないので、22 Ω を外に付けます。人が触れるコネクタなら、USB 用の静電気保護部品も入れてください。

## プログラム

USB キーボードで打った文字を、UART（GP0、115200 bps）に出す例です。PIO が信号を、TinyUSB が機器とのやり取りを受け持つので、書くのは「届いたキーをどうするか」だけです。

### ビルド

先に、このフォルダーで `git clone https://github.com/sekigon-gonnoc/Pico-PIO-USB` を実行します。TinyUSB は Pico SDK に入っています。

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/usbhost -B build/usbhost -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/usbhost
```

`build/usbhost/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

### [main.c](main.c)

```c
// USB キーボードで打った文字を、UART (GP0) に出す
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/clocks.h"
#include "pio_usb.h"
#include "tusb.h"

#define USB_DP_PIN 8    // D+ = GP8。D− は自動で次の GP9

static const uint8_t ascii[128][2] = { HID_KEYCODE_TO_ASCII };

// コア 1: USB ホスト専用
static void core1_main(void) {
  pio_usb_configuration_t cfg = PIO_USB_DEFAULT_CONFIG;
  cfg.pin_dp = USB_DP_PIN;
  tuh_configure(1, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &cfg);
  tuh_init(1);
  while (true) tuh_task();
}

int main(void) {
  set_sys_clock_khz(120000, true);   // 12 MHz の倍数にする
  stdio_init_all();
  printf("USB host start\n");
  multicore_launch_core1(core1_main);
  while (true) tight_loop_contents();  // コア 0 は自由に使える
}

// つながったとき
void tuh_hid_mount_cb(uint8_t dev, uint8_t idx, const uint8_t *desc, uint16_t len) {
  (void)desc; (void)len;
  printf("connected: address %u\n", dev);
  if (tuh_hid_interface_protocol(dev, idx) == HID_ITF_PROTOCOL_KEYBOARD)
    tuh_hid_receive_report(dev, idx);
}

// キーの状態が届いたとき
void tuh_hid_report_received_cb(uint8_t dev, uint8_t idx, const uint8_t *report, uint16_t len) {
  static uint8_t prev;
  const hid_keyboard_report_t *k = (const hid_keyboard_report_t *)report;
  if (len >= sizeof(*k)) {
    uint8_t key = k->keycode[0];
    bool shift = k->modifier & (KEYBOARD_MODIFIER_LEFTSHIFT | KEYBOARD_MODIFIER_RIGHTSHIFT);
    if (key && key != prev && key < 128) putchar(ascii[key][shift]);
    prev = key;
  }
  tuh_hid_receive_report(dev, idx);   // 次の報告を頼む
}
```

<details>
<summary>tusb_config.h</summary>

```c
#pragma once
#define CFG_TUSB_OS          OPT_OS_PICO
#define CFG_TUH_ENABLED      1
#define CFG_TUH_RPI_PIO_USB  1   // PIO のホストを使う
#define CFG_TUH_HUB          1
#define CFG_TUH_DEVICE_MAX   4
#define CFG_TUH_HID          4
#define CFG_TUH_ENUMERATION_BUFSIZE 256
```

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(usb_host C CXX ASM)
pico_sdk_init()
add_subdirectory(Pico-PIO-USB)   # git clone したフォルダー

add_executable(usb_host main.c
  ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/hcd_pio_usb.c
  ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/dcd_pio_usb.c)
target_compile_definitions(usb_host PRIVATE PIO_USB_USE_TINYUSB)
target_include_directories(usb_host PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(usb_host pico_stdlib pico_multicore pico_pio_usb tinyusb_host)
pico_enable_stdio_uart(usb_host 1)
pico_add_extra_outputs(usb_host)
```

</details>

<b>この例は、RP2350Bボードの設定でビルドできることまで確かめています。</b> 実機での動作は、試作品で確かめてからお知らせします。

## 使う前に知っておきたいこと

- <b>クロックは 12 MHz の倍数にします。</b> RP2350 の標準の 150 MHz は倍数ではありません。例では、ライブラリのサンプルと同じ 120 MHz にしています。
- <b>速さは 12 Mbps と 1.5 Mbps です。</b> 480 Mbps のハイスピードでは通信できません。キーボードやゲームパッドのほか、フルスピードでも動く機器に向いています。
- <b>D+ と D− は、隣り合う番号の GPIO にします。</b> GP31 と GP32 の組だけは避けてください。1 つの PIO が同時に扱えるのは GP0〜31 か GP16〜47 で、今のライブラリはこの組のときに範囲を正しく切り替えません。
- <b>RP2350 の A2 版では、プルダウン抵抗に注意が要ります。</b> 入力ピンの電圧が 2.2 V 付近に張り付く不具合（RP2350-E9）があり、データシートは 8.2 kΩ 以下の外付け抵抗を求めています。USB の標準の 15 kΩ では足りないおそれがあります。A3 版で修正されています。
- <b>USB の認証を受けた方法ではありません。</b> 試作や自分で使う装置に向いています。製品に使うときは、つなぐ機器との組み合わせを十分に確かめてください。

---

[サンプルの一覧へ戻る](../../README.md)
