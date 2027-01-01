# Pico 2 で Zephyr を動かす

[Zephyr](https://www.zephyrproject.org/) は、小さなマイコン向けのオープンソースの OS です。Raspberry Pi Pico 2 に公式に対応しています。

このサンプルは、LED（GP25）を点滅させながら、シェルの命令で速さを変えます。

> [!WARNING]
> USB と UART のシェル、点滅の間隔を、Pico 2 の実機で確かめました。公式の `blinky` は、PC 上の模擬実行までです。

Pico 2 W では、LED のつなぎ方が違うので動きません。

## 準備

Ubuntu 24.04（Windows の WSL）で確かめました。Zephyr v4.5.1、Zephyr SDK 1.0.1 を使います。

```sh
sudo apt install git python3-venv device-tree-compiler gperf
mkdir ~/zephyrproject
cd ~/zephyrproject
python3 -m venv .venv
. .venv/bin/activate
pip install west cmake ninja
west init -m https://github.com/zephyrproject-rtos/zephyr --mr v4.5.1 -o=--depth=1 .
west update --narrow -o=--depth=1 cmsis_6 hal_rpi_pico picolibc
pip install -r zephyr/scripts/requirements-base.txt
west sdk install --version 1.0.1 -t arm-zephyr-eabi
```

## ビルド

まず、公式の見本で LED が点滅することを確かめます。

```sh
west build -b rpi_pico2/rp2350a/m33_0 -d build/blinky zephyr/samples/basic/blinky
```

次に、このサンプルを作ります。`-S cdc-acm-console` を付けると、文字の出入りが USB になります。外すと UART（GP0 が送信、GP1 が受信、115200 bps）になります。

```sh
west build -b rpi_pico2/rp2350a/m33_0 -d build/shell -S cdc-acm-console <このフォルダー>
```

BOOTSEL を押したまま USB でつなぎ、出てきたドライブに `build/shell/zephyr/zephyr.uf2` をコピーします。

## 使い方

シリアルの端末ソフトで COM ポートを開きます。

```
uart:~$ blink 100
100 ミリ秒ごとに切り替えます
uart:~$ kernel uptime
Uptime: 5503 ms
```

`blink` と `bootsel` は、このサンプルで作った命令です。`blink` は 10〜10000 ミリ秒で指定します。`bootsel` を打つと書き込みモードになるので、BOOTSEL ボタンを押さずに次のプログラムを書き込めます。`kernel`、`device` などは、Zephyr に初めから入っています。

## 中身

| ファイル | 内容 |
|---|---|
| `prj.conf` | 使う機能。`CONFIG_SHELL=y` の 1 行でシェルが入る |
| `src/main.c` | LED の点滅と、`blink` の命令 |
| `CMakeLists.txt` | ビルドの設定 |

USB の番号は、Zephyr の試験用です。製品として配る物には使えません。
