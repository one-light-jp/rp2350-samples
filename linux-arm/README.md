# Arm 版 Linux（Pico 2、RP2350Bボード）

RP2350 の Arm コア（Cortex-M33）で、公式の Linux 6.15 を動かします。カーネルとコマンドは、フラッシュに置いたまま動かします。

| | Pico 2 | RP2350Bボード（標準版） |
|---|---|---|
| Linux の RAM | SRAM 504 KB | PSRAM 8 MB |
| シェルが待っているときの空き | 84 KB | 5,384 KB |
| カーネルの切り詰め | あり（`kernel/shrink.sh`） | なし |
| 1 ファイルの上限 | 16 KB | 1 MB（`ulimit -f` で変えられる） |
| 電源を切っても残るディスク | なし | `/data`、10.7 MB（フラッシュの中、JFFS2） |
| パイプ | 2 つまで。失敗もある | 5 つで確認 |
| Python | 入らない | MicroPython 1.22.2 |
| 追加のコマンド | | `top`、`less`、`awk`、`tar`、`gzip` など |
| コア 1 | これから | FreeRTOS。`/dev/core1` で命令を送り、カラー LED（GP44）を光らせる |
| USB で PC につなぐ | これから | COM ポート（シェル）と LAN（ブラウザーで開くページ）の複合デバイス |
| LED（GP6、GP7）とボタン（GP16） | 使わない | `/sys/class/leds`、`/sys/class/gpio` |

> [!WARNING]
> Pico 2 版は、実機で動きました（2027 年 1 月 1 日、1 枚）。RP2350Bボード版は、PC 上の模擬実行までです。**RP2350Bボードの実機では未確認です。**

## 今できること（Pico 2）

シェル（BusyBox の hush）で、`ls`、`ps`、`free`、`cat`、`vi`、`grep` などが使えます。

```
# uname -a
Linux (none) 6.15.0-rp2350 #15 ... armv7ml GNU/Linux
# free
              total        used        free      shared  buff/cache   available
Mem:            416         308          84           0          24          68
# ls /bin | wc -l
46
```

RAM が少ないので、できないこともあります。

- パイプでつなげるのは 2 つまでです。`ls /bin | wc -l` は実機で 40 回とも動きましたが、`grep` は続いた 12 KB の空きが要り、メモリー不足で止められることがあります（`ps | grep init` は、12 回のうち 1 回だけのときも、19 回のうち 17 回のときもありました）。3 つは、ほとんど動きません。
- 片方が止められると、答えを待ったままになることがあります。Ctrl-C でシェルに戻れます。
- `/tmp` は RAM の上にあります。使い切ると `rm` も動かなくなるので、1 ファイルを 16 KB までに制限しています。電源を切ると消えます。
- メモリーが足りないときは、大きいプログラムが止められます。シェルには戻れます。

## 2 つのコアの使い方

コア 0 で Linux、コア 1 で PIO などの入出力を動かします。Pico 2 は、まだコア 0 だけです。Pico 2 では、504 KB を Linux に、残りの 16 KB を起動プログラムとコア 1 用に分けてあります。RP2350Bボードでは、SRAM 520 KB のうち、フラッシュを書く関数の 7 KB ほど（先頭と 0x20080000）を除いて、コア 1 用に空けてあります。

1 つの Linux で 2 コアを使う形（SMP）は、Linux 6.15 では Cortex-M に対応していません。

## 構築

Ubuntu 24.04（WSL でも可）で、カーネルを作ります。`linux-6.15.tar.xz` は [kernel.org](https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.15.tar.xz) から取得します。

```sh
sudo apt install build-essential bc bison flex python3 device-tree-compiler gcc-arm-none-eabi
bash build.sh linux-6.15.tar.xz ~/linux-pico2
```

次に、BusyBox と、そのためのコンパイラーを作ります。[Buildroot](https://github.com/buildroot/buildroot) の 00b30f88 で確かめました。24 スレッドの PC で 17 分かかりました。作業フォルダーは、カーネルと同じ場所にします。

```sh
sudo apt install rsync cpio unzip file wget
bash user/build.sh buildroot ~/linux-pico2
cd ~/linux-pico2
for n in bootsel reboot; do user/host/bin/arm-linux-gcc -Os -s -static -Wl,-no-pie -ffunction-sections -Wl,--gc-sections -o $n <このフォルダー>/user/reboot.c; done
python3 <このフォルダー>/user/mkromfs.py init.elf user/target/bin/busybox user/build/busybox-*/busybox.links <このフォルダー>/user/root rootfs.romfs 8 bootsel reboot
```

起動プログラムは [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.3.0 で作り、1 つにまとめます。

```sh
cmake -S boot -B build/boot -G Ninja -DPICO_BOARD=pico2
cmake --build build/boot
python3 pack.py build/boot/boot.bin ~/linux-pico2/pico2.dtb ~/linux-pico2/xipImage ~/linux-pico2/rootfs.romfs flash.bin
picotool uf2 convert flash.bin -t bin linux-pico2.uf2 -t uf2 -o 0x10000000 --family rp2350-arm-s --abs-block
```

### RP2350Bボード

違う所だけを書きます。BusyBox は、`user/build.sh` のあとに、コンパイラーを使い回して作り直します。

```sh
bash build.sh linux-6.15.tar.xz ~/linux-rp2350b rp2350b
bash user/build.sh buildroot ~/linux-rp2350b
bash user/busybox-rp2350b.sh ~/linux-rp2350b
bash user/micropython.sh micropython-1.22.2.tar.xz ~/linux-rp2350b
cd ~/linux-rp2350b
python3 <このフォルダー>/user/mkromfs.py init.elf bb/busybox bb/busybox.links <このフォルダー>/user/root,<このフォルダー>/user/root-rp2350b rootfs.romfs 64 micropython io.bin bootsel reboot
```

`bootsel` と `reboot` は、Pico 2 と同じコマンドで作ります。

```sh
cmake -S boot -B build/boot-rp2350b -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/../boards
cmake --build build/boot-rp2350b
python3 pack.py build/boot-rp2350b/boot.bin ~/linux-rp2350b/rp2350b.dtb ~/linux-rp2350b/xipImage ~/linux-rp2350b/rootfs.romfs flash.bin rp2350b
```

UF2 にするコマンドは同じです。

フラッシュの使い方は次のとおりです。

| 場所 | 中身 |
|---|---|
| 0x10000000 | 起動プログラムとデバイスツリー（256 KB） |
| 0x10040000 | カーネル（3 MB まで。今は 2.2 MB） |
| 0x10340000 | コマンドの romfs（2 MB まで。今は 792 KB） |
| 0x10540000〜0x10FEFFFF | 読み書きできるディスク `/data`（10.7 MB） |
| 0x10FF0000 | 予備（64 KB） |

- UF2 は、ディスクの範囲に書きません。Linux を書き直しても、`/data` のファイルは残る作りです。
- 初めて起動したときは、ディスク全体を消します。30 秒ほど、動きがぎこちなくなります。途中で電源が切れても、次の起動で続きを行います。
- 書いている間は、Linux 全体が止まります（目安は 256 バイトで 0.4 ミリ秒、64 KB の消去で 0.15 秒）。その間に UART へ 32 文字より多く届くと、こぼれます。手で打つ分には問題ない見込みです。
- 頻繁に書く用途には向きません。フラッシュの寿命は、1 か所につき 10 万回ほどです。

### コア 1

コア 1 では、Linux と別に [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel) を動かします。FreeRTOS の本体は、このリポジトリに入れていません。[V11.3.4](https://github.com/FreeRTOS/FreeRTOS-Kernel/releases/tag/V11.3.4) を取って、`FREERTOS_KERNEL_PATH` にフォルダーを入れてください（MIT ライセンス）。プログラムは `core1/` にあり、次のように作ります。できた `io.bin` を、上の `mkromfs.py` に渡すと `/lib/core1` に入ります。

```sh
export FREERTOS_KERNEL_PATH=<FreeRTOS-Kernel のフォルダー>
cmake -S core1 -B build/core1 -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/../boards
cmake --build build/core1
```

```sh
cat /lib/core1/io.bin > /dev/core1fw      # プログラムを入れて、コア 1 を起こす
echo fill 0 0 255 > /dev/core1            # 8 個とも青
echo set 2 255 0 0 > /dev/core1           # 3 個目だけ赤
echo rainbow > /dev/core1                 # 虹
echo status > /dev/core1; head -1 /dev/core1
echo tasks > /dev/core1; head -5 /dev/core1   # タスクの一覧
: > /dev/core1fw                          # 止める
```

- 仕事ごとに、タスクを 1 つ作ります。自分の仕事は、`core1/led.c` を見本にタスクの関数を書き、`core1/io.c` の `app_main` に `c1_task("名前", 関数, スタックのバイト数, 優先度)` を追加します。ソースのファイルは `core1/CMakeLists.txt` に追加します。できた `io.bin` は、`/data` に置いて、書き込み直さずに試せます。
- 優先度は 1〜7 で、大きいほど先に動きます。1 刻みは 1 ミリ秒です。FreeRTOS の関数を呼ぶ割り込みの優先度は、0x40〜0xF0 にしてください。
- スタックがあふれると、コア 1 の全部のタスクが止まり、`/dev/core1` にタスクの名前が出ます。プログラムを入れ直すと、また動きます。
- タスクのスタックと queue は、64 KB の場所から取ります（`core1/FreeRTOSConfig.h` の `configTOTAL_HEAP_SIZE`）。
- 使ってよい物は、SRAM の 0x20010000〜0x2007FFFF、PIO、DMA、TIMER1、GP0・GP1・GP6・GP7・GP47 以外のピンです。
- フラッシュと PSRAM には触れないでください。Linux がフラッシュに書いている間は読めません。
- 止めると、PIO と DMA もリセットします。

### Python

[MicroPython](https://micropython.org/) を `python`（`micropython` も同じ）で起動できます。もとのファイルは https://micropython.org/resources/source/ から取ってください。

```sh
python                      # 対話。終わるときは Ctrl-D
python /data/led.py         # ファイルを動かす
python -X heapsize=1900K /data/big.py
```

- Python が使うメモリーは、初めは 960 KB です。`-X heapsize=` で 1900K ほどまで広げられます。続いた場所が取れないときは、小さくして始め、`heap: 405 KB` のように大きさを知らせます。UART には、カーネルのメモリーの記録も出ます。
- `socket` で、USB の LAN の先の PC と通信できます（TCP と UDP）。PC の番地は 192.168.7.2 です。`ssl` はありません。
- LED とボタンは、`/sys/class/leds` と `/sys/class/gpio` のファイルを読み書きして使います。`machine.mem32` で、周辺回路のレジスターも読み書きできます。
- スレッド、`machine.Pin`、`rp2.PIO` はありません。NumPy などの、PC の Python 用のライブラリも使えません。
- MMU がないので、`machine.mem32` ででたらめな番地に書くと、Linux ごと止まることがあります。

## 書き込み

BOOTSEL を押しながらつなぎ、`linux-pico2.uf2` をコピーします。前に入っていたプログラムは消えます。

2 回目からは、シェルで `bootsel` と打つと、ボタンを押さずに書き込みモードに入ります。`reboot` は、Linux を起動し直します。

### USB で PC につなぐ（RP2350Bボード）

書き込んだ後、そのまま USB ケーブルをつないでおくと、PC からは **シリアルの端末**と **LAN** の 2 つに見えます（複合デバイス）。

| PC から | 使い方 |
|---|---|
| シリアルの端末（CDC ACM） | Windows 10 以降では COM ポート、Linux では `/dev/ttyACM0`。Tera Term や `screen` で開くと、シェルが使える。速さの設定は、どれでも同じ |
| LAN（CDC NCM） | PC の番地は自動で決まる（192.168.7.2）。ブラウザーで <http://192.168.7.1/> を開くと、カラー LED を動かすページが出る |

- LAN のドライバーは、Windows 11 と Linux に初めから入っている物を使う作りです（Windows での動作は未確認）。
- PC のインターネットの通信には影響しません。ボードは、出口や DNS を教えません。逆に、ボードからインターネットへも出られません。
- 自分のページは `/data/www` に置きます。`cp -r /www /data/www` で写してから変え、電源を入れ直すと、そちらが出ます。`cgi-bin` に実行できるスクリプトを置くと、開いたときに動きます。
- ファイルは、ボードで `nc -l -p 1234 > /data/a`、PC で `nc -N 192.168.7.1 1234 < a` のように送れます。ボードの物は `/data/www` に置けば、ブラウザーで受け取れます。
- ページにパスワードはありません。開けるのは、USB でつないだ PC だけです。
- Python で作った Web サーバーの見本が `/usr/py/web.py` にあります。`python /usr/py/web.py` で始め、PC で <http://192.168.7.1:8080/> を開くと、カラー LED の色を選べ、ボタン（GP16）を押した回数が出ます。変えるときは `/data` に写します。
- 起動の途中の文字は USB には出ません。見たいときは、下の UART を使います。USB と UART のシェルは、同時に使えます。
- ケーブルを抜いて挿し直すと、新しいシェルになります。前のシェルで動かしていたプログラムは終わります。
- ボードの側では、端末は `/dev/ttyGS0`、LAN は `usb0` です。起動時の設定は `user/root-rp2350b/etc/rc` にあります。
- USB の番号（VID:PID）は、Linux の試験用の 1D6B:0104 です。製品として配る物には使わないでください。

### UART

3.3 V の USB シリアル変換を、GP0（TX）は変換の RX へ、GP1（RX）は変換の TX へ、GND は GND へつなぎ、115200 bps で開きます。変換の電源の線（VCC）はつなぎません。信号が 3.3 V の品でも、この線は 5 V のことがあります。

## 模擬実行

```sh
gcc -O2 -o m33emu emu/m33emu.c -lm
printf 'uname -a\n\002free\n' > in.txt      # \002 は、プロンプトが出るまで待つ印
./m33emu flash.bin 6 in.txt      # 6 秒動かす。in.txt の文字は、起動の 3 秒後から打ち込まれる
USBIN=in.txt USBOUT=out.txt ./m33emu flash.bin 6      # USB につないだ PC から打ち込み、届いた文字を out.txt に入れる
```

この模擬実行は、ほかのサンプルの確認にも使っています。`SMP=1` を付けると、2 つのコアで 1 つのプログラムを動かします（`fmp3`、`mixed`）。`HSTX=絵.ppm` を付けると、HSTX のピンの信号を読み戻して、絵にします（`hstx`）。1 命令を 1 クロックと数えるので、速さの測定には使えません。

`TAP=名前` を付けると、USB の LAN の先を、PC の Linux の通信機能につなげます。sudo は要りません。

```sh
unshare -Urn bash -c 'TAP=t0 ./m33emu flash.bin 30 & sleep 3; ip addr add 192.168.7.2/24 dev t0; curl http://192.168.7.1/; wait'
```

## 中身

| 場所 | 内容 |
|---|---|
| `boot/` | 起動プログラム。クロックと UART を用意し、CPU の設定を元に戻してから Linux へ移る |
| `kernel/timer-rp2350.c` | 時計のドライバー（TIMER0） |
| `kernel/pico2.dts`、`pico2.config` | デバイスツリーとカーネルの設定 |
| `kernel/rp2350b.dts`、`rp2350b.config` | RP2350Bボード用。設定は、Pico 2 と違う所だけ |
| `core1/` | コア 1 で動かすプログラム。FreeRTOS の上で動く。`start.c` が土台、`io.c` が命令を受けるタスク、`led.c` がカラー LED のタスク、`FreeRTOSConfig.h` が設定 |
| `kernel/core1-rp2350.c` | コア 1 を起こし、文字をやり取りするドライバー（`/dev/core1`、`/dev/core1fw`） |
| `kernel/usb-rp2350.c` | USB のドライバー（RP2350Bボード用）。Linux の USB デバイスの仕組みから使う |
| `kernel/gadget-rp2350.c` | PC から見える形（シリアルの端末 + LAN） |
| `user/root-rp2350b/` | RP2350Bボードの起動時の設定（DHCP、httpd）、ページ、Python の見本（`usr/py/web.py`） |
| `user/micropython.sh`、`user/micropython/` | MicroPython の作り方と設定（RP2350Bボード用） |
| `kernel/mtd-rp2350.c` | フラッシュを読み書きするドライバー（RP2350Bボード用） |
| `user/busybox-rp2350b.sh`、`.config` | RP2350Bボード用の BusyBox |
| `kernel/shrink.sh` | SRAM に収めるための、カーネルの変更 |
| `user/init.c` | 最初のプログラム。端末でシェルを起動する |
| `user/reboot.c` | `bootsel` と `reboot` |
| `user/build.sh`、`*.config` | BusyBox と C ライブラリーの設定と構築 |
| `user/mkromfs.py` | BusyBox をフラッシュから直接動かせる形で、romfs に入れる |
| `emu/` | PC 上の模擬実行 |

## 気をつける所

- **割り込みの優先度**: Pico SDK は、起動時に全部の割り込みを 0x80 にします。Linux 6.15 の NVIC ドライバーは、これを 0 に戻す書き込みの番地が 0x100 ずれています。そのままだと時計の割り込みが受けられず、`Calibrating delay loop` の手前で止まります。起動プログラムで 0 に戻しています。
- **排他の命令**: Pico SDK は、LDREX/STREX の判定を CPU の外の回路に任せる設定（`ACTLR.EXTEXCLALL`）を入れます。この回路は SRAM しか見ていないので、PSRAM では STREX がいつも失敗し、Linux が止まります。起動プログラムで消しています。CPU の中のレジスターには `hw_clear_bits` が効かないので、ふつうの読み書きで消します。
- **フラッシュの書き込み**: 書いている間は、フラッシュ（カーネル）も PSRAM（スタックとデータ）も読めません。`boot/main.c` が SRAM に残した関数と作業場所を使い、割り込みを止めて書きます。Linux はコプロセッサーを全部止めて動かすので、ブート ROM の関数が使う RCP だけ、その間は有効にします。コア 1 を使うときも、書いている間はフラッシュと PSRAM に触れられません。
- **乱数**: 種がないと、カーネルの乱数が使えるまで 3 分近くかかりました（模擬実行での値）。起動プログラムが RP2350 の乱数の回路から種を取り、`mtd-rp2350.c` がカーネルへ渡します（RP2350Bボードだけ）。
- **MicroPython の例外**: 1.22.2 の機械語の例外処理は、GCC 14 の最適化で「戻り先を 1 つ戻す」行が消え、止まります。`MICROPY_NLR_SETJMP` を使います。
- **メモリー（Pico 2）**: 元の設定では、途中で SRAM が足りなくなります。ページの管理表、per-CPU の領域、非常用の空き、スレッドのスタックなどを小さくしました。変えた所と理由は `kernel/shrink.sh` にあります。
- **ファイルの控え（Pico 2）**: 読んだファイルの控え（ページキャッシュ）は、31 ページたまるまで「捨ててよい」名簿に載りません。この RAM では、その手前で尽き、命令を続けて打つと全部止められるようになりました。足りなくなったら `lru_add_drain()` で先に載せるように、`mm/vmscan.c` に 1 行加えました。
- **再起動**: `timer-rp2350.c` が、ウォッチドッグで全体をリセットします。`bootsel` のときは、ウォッチドッグの SCRATCH0 に印を残し、起動プログラムが見て、ブート ROM の書き込みモードに入ります。
- **静的リンク**: FDPIC の GCC 14.3 は、`-static` でもリンカーに `-pie` を渡します。そのままだと動的リンカーを探しに行き、起動できません。`-Wl,-no-pie` で打ち消しています。
- **C ライブラリーのバッファー**: uClibc-ng の標準入出力のバッファーは 4 KB が 2 本で、プログラムごとに 8 KB 使います。512 バイトにしました。

## ライセンス

`kernel/` の `.c` は GPL-2.0 です。ほかは [MIT ライセンス](../LICENSE)です。構築してできる UF2 には Linux（GPL-2.0）が入るので、ほかの人に配るときは条件を確かめてください。
