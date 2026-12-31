# Arm 版 Linux（Pico 2）

RP2350 の Arm コア（Cortex-M33）で、公式の Linux 6.15 を動かします。Pico 2 の SRAM 520 KB だけを使い、PSRAM は要りません。カーネルはフラッシュに置いたまま動かします。

> [!WARNING]
> 作りかけです。PC 上の模擬実行で、起動の文字と最初のプログラム（`/init`）までを確かめました。**実機では未確認です。** シェルはまだありません。

## 今できること

```
RP2350 (Arm) boot
[    0.000000] Booting Linux on physical CPU 0x0
[    0.000000] OF: fdt: Machine model: Raspberry Pi Pico 2
...
Hello from user mode (Arm Cortex-M33)
......                                  ← 1 秒に 1 個
```

## 2 つのコアの使い方（予定）

コア 0 で Linux、コア 1 で USB や PIO などの入出力を動かします。今はコア 0 だけです。480 KB を Linux に、残りの 40 KB をコア 1 用に分けてあります。

1 つの Linux で 2 コアを使う形（SMP）は、Linux 6.15 では Cortex-M に対応していません。

## 構築

Ubuntu 24.04（WSL でも可）で、カーネルを作ります。`linux-6.15.tar.xz` は [kernel.org](https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.15.tar.xz) から取得します。

```sh
sudo apt install build-essential bc bison flex python3 device-tree-compiler gcc-arm-none-eabi
bash build.sh linux-6.15.tar.xz ~/linux-pico2
```

起動プログラムは [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.3.0 で作り、1 つにまとめます。

```sh
cmake -S boot -B build/boot -G Ninja -DPICO_BOARD=pico2
cmake --build build/boot
python3 pack.py build/boot/boot.bin ~/linux-pico2/pico2.dtb ~/linux-pico2/xipImage flash.bin
picotool uf2 convert flash.bin -t bin linux-pico2.uf2 -t uf2 -o 0x10000000 --family rp2350-arm-s --abs-block
```

## 書き込み

BOOTSEL を押しながらつなぎ、`linux-pico2.uf2` をコピーします。前に入っていたプログラムは消えます。

文字は UART に出ます。3.3 V の USB シリアル変換を、GP0（TX）は変換の RX へ、GND は GND へつなぎ、115200 bps で開きます。

## 模擬実行

```sh
gcc -O2 -o m33emu emu/m33emu.c
./m33emu flash.bin 6
```

## 中身

| 場所 | 内容 |
|---|---|
| `boot/` | 起動プログラム。クロックと UART を用意し、CPU の設定を元に戻してから Linux へ移る |
| `kernel/timer-rp2350.c` | 時計のドライバー（TIMER0） |
| `kernel/pico2.dts`、`pico2.config` | デバイスツリーとカーネルの設定 |
| `kernel/shrink.sh` | SRAM に収めるための、カーネルの変更 |
| `init/` | 最初に動く小さなプログラム |
| `emu/` | PC 上の模擬実行 |

## 気をつける所

- **割り込みの優先度**: Pico SDK は、起動時に全部の割り込みを 0x80 にします。Linux 6.15 の NVIC ドライバーは、これを 0 に戻す書き込みの番地が 0x100 ずれています。そのままだと時計の割り込みが受けられず、`Calibrating delay loop` の手前で止まります。起動プログラムで 0 に戻しています。
- **メモリー**: 元の設定では、途中で SRAM が足りなくなります。ページの管理表、per-CPU の領域、非常用の空き、スレッドのスタックを小さくしました。

## ライセンス

`kernel/timer-rp2350.c` は GPL-2.0 です。ほかは [MIT ライセンス](../LICENSE)です。構築してできる UF2 には Linux（GPL-2.0）が入るので、ほかの人に配るときは条件を確かめてください。
