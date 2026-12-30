# RP2350Bボードで Linux を動かす

RP2350 の RISC-V コア（MMU なし）と PSRAM 8 MB で、Linux 6.15 と BusyBox を動かします。[pi-pico2-linux](https://github.com/Mr-Bossman/pi-pico2-linux)を、RP2350Bボードで動かすためのファイルです。もとのプロジェクトは入っていないので、GitHub から取得して、このボードで違う所だけを変えます。確かめた版は `ba819a8` です。

> [!WARNING]
> PC 上の模擬実行で確かめたものです。実機では、まだ動かしていません。PSRAM のない廉価版では動きません。

## 構築

Ubuntu 24.04（WSL でも可）で行います。空き容量は 10 GB ほど、時間は 30 分ほど要ります。

```sh
sudo apt install build-essential git bc bison flex cpio rsync unzip wget file python3

mkdir -p ~/rp2350-linux && cd ~/rp2350-linux
git clone https://github.com/Mr-Bossman/pi-pico2-linux
cd pi-pico2-linux
git checkout ba819a8
git submodule update --init

# 取得したファイルを RP2350Bボード用に変える。<ここ> は、このフォルダーの場所
bash <ここ>/sync.sh ~/rp2350-linux/pi-pico2-linux

export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
make -C buildroot O=$HOME/rp2350-linux/out BR2_EXTERNAL=$PWD rp2350b-board_defconfig
make -C ~/rp2350-linux/out
```

`~/rp2350-linux/out/images/flash-image.uf2` ができます。BOOTSEL で書き込み、GP0（TX）と GP1（RX）を 3.3 V の USB シリアル変換につないで、115200 bps で開きます。

## 模擬実行

```sh
gcc -O3 -o rp2350emu emu/rp2350emu.c
printf 'uname -a\nps\nprimes 100000\n' > try.txt
./rp2350emu ~/rp2350-linux/out/images/flash-image.bin try.txt 20
```

## 中身

| 場所 | 内容 |
|---|---|
| `tree/` | もとのプロジェクトに追加するファイル。デバイスツリー（`rp2350b-board.dts`）と構築の設定（`defconfig.add`）は、違う所だけ。カーネルと BusyBox の追加の設定、例のプログラム（`src/primes.c`）も入っている |
| `adapt.py` | 取得したファイルを読んで、書き換える。PSRAM の CS を GPIO47 に変え、LED（GP6、GP7）とボタン（GP16）のピンを用意する。想定と違う版なら、何も書かずに止まる |
| `sync.sh` | 上の 2 つを、まとめて行う |
| `emu/` | PC 上の模擬実行 |

## ライセンス

このフォルダーの中身は [MIT ライセンス](../LICENSE)です。構築してできる `flash-image.uf2` には、Linux と BusyBox（GPL-2.0）や、もとのプロジェクトのブートローダーが入ります。ほかの人に配るときは、それぞれの条件を確かめてください。
