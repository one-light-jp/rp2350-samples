# Pico 2 で TOPPERS/FMP3 を動かす

[TOPPERS/FMP3](https://www.toppers.jp/fmp3-kernel.html) は、日本で作られている、マルチコア対応のリアルタイム OS です。1 つの OS が 2 つのコアを受け持ちます。公式サイトに Raspberry Pi Pico 2 用のパッケージがあります。

このサンプルは、LED（GP25）を点滅させるタスクが、**動いている途中で隣のコアへ引っ越します**。

> [!WARNING]
> Pico 2 の実機で、点滅の間隔、引っ越し、命令の `m`、`s`、`t` を確かめました（記録を取るための部分を加えた版）。命令の `a` は模擬実行までです。

Pico 2 W では、LED のつなぎ方が違うので光りません。

## 準備

Ubuntu 24.04（Windows の WSL）で確かめました。FMP3 3.4.0（パッケージは 20260719 版）を使います。

```sh
sudo apt install ruby make gcc-arm-none-eabi libnewlib-arm-none-eabi unzip curl
mkdir ~/fmp3-pico2
cd ~/fmp3-pico2
curl -L -o fmp3.zip https://www.toppers.jp/download.cgi/fmp3_rp2350_pico2_gcc-20260719.zip
unzip fmp3.zip
```

## ビルド

`<このフォルダー>` は、この README があるフォルダーの場所に置きかえます。

```sh
mkdir app
cd app
ruby ../fmp3_3.4/configure.rb -T rp2350_pico2_gcc -w -a <このフォルダー> -A app -S "syslog.o banner.o serial.o serial_cfg.o logtask.o"
make PRC_NUM=2
arm-none-eabi-objcopy -O binary fmp fmp.bin
python3 <このフォルダー>/uf2.py fmp.bin fmp.uf2
```

`PRC_NUM=2` は、使うコアの数です。付け忘れると 1 コア用になり、このサンプルはビルドできません。

BOOTSEL を押したまま USB でつなぎ、出てきたドライブに `fmp.uf2` をコピーします。

## 使い方

LED だけで様子が分かります。5 秒ごとに引っ越し、コア 0 にいる間は 0.1 秒ごと、コア 1 にいる間は 0.5 秒ごとに切り替わります。

命令を使うときは、USB シリアル変換器（3.3 V）を GP0（送信）と GP1（受信）につなぎ、115200 bps で開きます。このパッケージは、Pico 2 の USB コネクターでは通信できません。

| キー | 動き |
|---|---|
| `m` | すぐに引っ越す（自動の引っ越しは止まる） |
| `a` | 自動の引っ越しの入り切り |
| `s` | タスクがどのコアにいるかと、仕事の回数を見る |
| `t` | 引っ越しの前後 80 ミリ秒の動きを記録して、書き出す |

## 中身

| ファイル | 内容 |
|---|---|
| `app.cfg` | タスクの一覧。どのコアで動けるかを、`CLASS` で決める |
| `app.c` | タスクのプログラム。引っ越しは `mig_tsk` の 1 行 |
| `app.h` | 優先度とスタックの大きさ |
| `uf2.py` | `fmp.bin` を UF2 にする |

## ライセンス

このフォルダーのファイルは MIT ライセンスです。FMP3 本体は入れていません。FMP3 は [TOPPERS ライセンス](https://www.toppers.jp/license.html) です。ビルドした物を配るときは、その条件に従ってください。
