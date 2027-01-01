# Pico 2 で FreeRTOS を動かす

[FreeRTOS](https://www.freertos.org/) は、世界中のマイコンで使われている、小さなリアルタイム OS です。このサンプルは、1 つの FreeRTOS で、RP2350 の 2 つのコアを使います（SMP）。

休まず計算する 3 つのタスクを、2 つのコアに割り振ります。**FreeRTOS に任せた場合と、コアを固定した場合**で、計算の回数をくらべられます。

> [!NOTE]
> Pico 2 の実機で、すべての命令を確かめました。Pico 2 W と RP2350Bボードでは未確認です。Pico 2 W では LED が光りません。RP2350Bボードには LED がないので、そのままではビルドできません。

## 準備

Ubuntu 24.04（Windows の WSL）で確かめました。Pico SDK 2.3.0 と FreeRTOS-Kernel V11.3.4 を使います。cmake は 4.5.2 で確かめました。

```sh
sudo apt install git cmake g++ make python3 gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib
mkdir ~/freertos-pico2
cd ~/freertos-pico2
git clone -b 2.3.0 --depth 1 https://github.com/raspberrypi/pico-sdk
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb
git clone -b V11.3.4 --depth 1 https://github.com/FreeRTOS/FreeRTOS-Kernel
git -C FreeRTOS-Kernel submodule update --init --depth 1 portable/ThirdParty/Community-Supported-Ports
git clone https://github.com/one-light-jp/rp2350-samples
```

RP2350 で動かすための部分は、`Community-Supported-Ports` の中にあります。

## ビルド

```sh
export PICO_SDK_PATH=$PWD/pico-sdk
export FREERTOS_KERNEL_PATH=$PWD/FreeRTOS-Kernel
cmake -S rp2350-samples/freertos -B build -DPICO_BOARD=pico2
cmake --build build -j4
```

BOOTSEL を押したまま USB でつなぎ、出てきたドライブに `build/freertos.uf2` をコピーします。LED が 0.25 秒ごとについたり消えたりすれば成功です。

## 使い方

シリアルの端末で、Pico 2 の COM ポートを開きます。

| キー | 動き |
|---|---|
| `f` | 3 つのタスクを FreeRTOS に任せ、1 秒間の計算を数える |
| `p` | A をコア 0、B と C をコア 1 に固定して数える |
| `o` | 3 つともコア 0 に固定して数える |
| `t` | 20 ミリ秒間の動きを記録して、書き出す |
| `b` | 書き込みモードにする（BOOTSEL のボタンは要らない） |

Pico 2 の実機（150 MHz）で測った、1 秒間の計算の回数です。

| 割り振り方 | A | B | C | 合計 |
|---|---|---|---|---|
| `f` 任せる | 14,168 | 14,126 | 14,126 | 42,420 |
| `p` 固定する | 21,183 | 10,624 | 10,622 | 42,429 |
| `o` 1 コアだけ | 7,047 | 7,046 | 7,068 | 21,161 |

## 中身

| ファイル | 内容 |
|---|---|
| `main.c` | タスクのプログラム。コアの指定は `vTaskCoreAffinitySet` の行 |
| `FreeRTOSConfig.h` | FreeRTOS の設定。コアの数など |
| `CMakeLists.txt` | Pico SDK に FreeRTOS を加える |

## ライセンス

このフォルダーのファイルは MIT ライセンスです。FreeRTOS の本体は入れていません。FreeRTOS も MIT ライセンスです。
