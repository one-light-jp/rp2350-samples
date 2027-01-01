# RP2350 サンプル集

有限会社ワンライトの、RP2350 のサンプルプログラムです。[RP2350Bボード](https://www.one-light.jp/product/rp2350b/)（RP2350B、フラッシュ 16 MB、PSRAM 8 MB）に合わせています。

> [!WARNING]
> RP2350Bボードの実機では、まだ確かめていません。2 コア特集の一部、オーバークロック、番外編の一部は、Pico 2 の実機で動かしました（それぞれの README に書いてあります）。ほかは、ビルドと PC 上の確認までです。

## Linux

[`linux/`](linux): RISC-V コアと PSRAM で、Linux 6.15 を動かします。構築の方法は、中の README と[ホームページ](https://www.one-light.jp/product/rp2350b/linux/)にあります。

[`linux-arm/`](linux-arm): Arm コアで Linux 6.15 を動かします。Pico 2 版（PSRAM なし）は実機で動きました。[ページ](https://www.one-light.jp/product/rp2350b/linux/pico2/)に、作った手順があります。RP2350Bボード版もあり、こちらは模擬実行までの確認です。

## PIO

配線としくみは、それぞれのフォルダーの README にあります。「ページ」は、図を動かして試せるホームページ版です。

| フォルダー | 内容 | 説明 |
|---|---|---|
| [`pio/logic/`](pio/logic) | PIO で作る論理回路 | [ページ](https://www.one-light.jp/product/rp2350b/pio/logic/) |
| [`pio/seg7/`](pio/seg7) | 7 セグ 4 桁のタイマー | [ページ](https://www.one-light.jp/product/rp2350b/pio/seg7/) |
| [`pio/usbhost/`](pio/usbhost) | USB キーボードをつなぐ（USB ホスト） | [ページ](https://www.one-light.jp/product/rp2350b/pio/) |
| [`pio/uart/`](pio/uart) | UART を 4 個増やして、USB 1 本で PC へ | [ページ](https://www.one-light.jp/product/rp2350b/pio/uart/) |
| [`pio/sd/`](pio/sd) | SD カードを 4 ビットモードで読み書き | [ページ](https://www.one-light.jp/product/rp2350b/pio/sd/) |
| [`pio/i2s/`](pio/i2s) | 電子ピアノ（I2S） | [ページ](https://www.one-light.jp/product/rp2350b/pio/i2s/) |
| [`pio/pdm/`](pio/pdm) | ボイスレコーダー（PDM マイク） | [ページ](https://www.one-light.jp/product/rp2350b/pio/pdm/) |
| [`pio/vga/`](pio/vga) | ブロック崩し（VGA 640×480） | [ページ](https://www.one-light.jp/product/rp2350b/pio/vga/) |
| [`pio/lcd/`](pio/lcd) | 8 ビット並列の LCD に、毎秒 60 画面 | [ページ](https://www.one-light.jp/product/rp2350b/pio/lcd/) |
| [`pio/can/`](pio/can) | 2 台を CAN でつなぐ | [ページ](https://www.one-light.jp/product/rp2350b/pio/can/) |
| [`pio/led/`](pio/led) | カラー LED（WS2812B） | [ページ](https://www.one-light.jp/product/rp2350b/pio/led/) |
| [`pio/encoder/`](pio/encoder) | ロータリーエンコーダを数える | [ページ](https://www.one-light.jp/product/rp2350b/pio/encoder/) |
| [`pio/ir/`](pio/ir) | 赤外線リモコンの送受信 | [ページ](https://www.one-light.jp/product/rp2350b/pio/ir/) |
| [`pio/stepper/`](pio/stepper) | ステッピングモーターを回す | [ページ](https://www.one-light.jp/product/rp2350b/pio/stepper/) |
| [`pio/ether/`](pio/ether) | LAN につなぐ（100 Mbps イーサネット、LAN8720A） | [ページ](https://www.one-light.jp/product/rp2350b/pio/ether/) |
| [`pio/hsusb/`](pio/hsusb) | 高速 USB デバイス（480 Mbps、FT232H、FT1248 モード） | [ページ](https://www.one-light.jp/product/rp2350b/pio/hsusb/) |

## 2 コア

同じ計算を 2 つのコアで分ける方法や、注意する所を、順番に紹介します。こちらも、説明はフォルダーの README にあります。

| フォルダー | 内容 | 説明 |
|---|---|---|
| [`multicore/first/`](multicore/first) | 2 つ目のコアを動かす | [ページ](https://www.one-light.jp/product/rp2350b/multicore/) |
| [`multicore/talk/`](multicore/talk) | コアどうしで話す（FIFO、キュー） | [ページ](https://www.one-light.jp/product/rp2350b/multicore/talk/) |
| [`multicore/race/`](multicore/race) | 2 コアの落とし穴 | [ページ](https://www.one-light.jp/product/rp2350b/multicore/race/) |
| [`multicore/split/`](multicore/split) | 計算を半分ずつ（マンデルブロ集合） | [ページ](https://www.one-light.jp/product/rp2350b/multicore/split/) |
| [`multicore/dedicated/`](multicore/dedicated) | 時間に厳しい仕事をまかせる | [ページ](https://www.one-light.jp/product/rp2350b/multicore/dedicated/) |
| [`multicore/limits/`](multicore/limits) | 速くならないとき | [ページ](https://www.one-light.jp/product/rp2350b/multicore/limits/) |
| [`multicore/riscv/`](multicore/riscv) | 同じ計算を Arm と RISC-V で比べる | [ページ](https://www.one-light.jp/product/rp2350b/multicore/riscv/) |

## 番外編

| フォルダー | 内容 | 説明 |
|---|---|---|
| [`overclock/`](overclock) | 禁断のオーバークロック（仕様の外の使い方。自己責任） | [ページ](https://www.one-light.jp/product/rp2350b/overclock/) |
| [`zephyr/`](zephyr) | Pico 2 で Zephyr を動かす | [ページ](https://www.one-light.jp/product/rp2350b/zephyr/) |
| [`fmp3/`](fmp3) | Pico 2 で TOPPERS/FMP3 を動かす（2 つのコアの間で、タスクが引っ越す） | [ページ](https://www.one-light.jp/product/rp2350b/fmp3/) |
| [`freertos/`](freertos) | Pico 2 で FreeRTOS を動かす（2 つのコアに、タスクを自動で割り振る） | [ページ](https://www.one-light.jp/product/rp2350b/freertos/) |
| [`mixed/`](mixed) | Arm と RISC-V を、1 つのチップで同時に動かす | [ページ](https://www.one-light.jp/product/rp2350b/mixed/) |
| [`hstx/`](hstx) | HSTX でテレビに映す（640×480、回るドーナツ。説明はフォルダーの README） | |

## ビルド

[Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.3.0 と Arm 用の GCC を使います。環境変数 `PICO_SDK_PATH` に SDK の場所を設定し、このフォルダーで実行します。

```sh
cmake -S pio/led -B build/led -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/led
```

`build/led/` にできた `.uf2` を、BOOTSEL で書き込みます。ほかのサンプルは、`pio/led` の所を変えます。

次の 2 つは、先に外部のファイルが要ります。

- `pio/uart`: [pico-examples](https://github.com/raspberrypi/pico-examples) の `pio/uart_rx/uart_rx.pio` を、`pio/uart/` に置く
- `pio/usbhost`: `pio/usbhost/` で `git clone https://github.com/sekigon-gonnoc/Pico-PIO-USB` を実行する

`multicore/riscv` を RISC-V で動かすには、RISC-V 用の GCC で `-DPICO_PLATFORM=rp2350-riscv` を付けてビルドします。

## サンプルを追加するとき

`pio/`、`multicore/` などの下に、題材ごとのフォルダーを 1 つ作り、`CMakeLists.txt` と `main.c` を入れます。種類が違う物は、新しいフォルダー（例: `usb/`）を上に作ります。上の表にも 1 行追加します。

## ライセンス

[MIT ライセンス](LICENSE)です。Copyright (c) 2026 有限会社ワンライト

次のファイルは、もとのライセンスに従います。

- `boards/rp2350b_board.h`: MIT、Copyright (c) 2026 RP2350B Board project（[全文](LICENSES/MIT-boards.txt)）
- `pio/i2s`・`pio/pdm`・`pio/vga` の `i2s.pio`: BSD-3-Clause、Copyright (c) 2020 Raspberry Pi (Trading) Ltd.（[全文](LICENSES/BSD-3-Clause-RaspberryPi.txt)）

`linux/` は、[pi-pico2-linux](https://github.com/Mr-Bossman/pi-pico2-linux) を利用者が取得して使います。もとのプロジェクトのファイルは、このリポジトリに入れていません。
