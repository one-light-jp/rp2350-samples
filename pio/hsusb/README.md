# PIO で高速 USB デバイス

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/hsusb/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードから 11 本の線が FT232H のモジュールにつながり、USB ケーブルで PC につながっている絵。PC の画面に、送る速さと受ける速さの棒が出ている" width="420">

RP2350 の USB は 12 Mbps です。FT232H という IC を PIO で操り、480 Mbps の高速 USB で PC とつなぎます。

PC から LED をつけ、送る速さと受ける速さを測ります。線の上では、毎秒 25 メガバイトです。

絵はイメージです。GND の線と抵抗は省いています。

## 何秒で送り終わる？

高速 USB の 1 ビットは、約 2 ナノ秒です。150 MHz の PIO の 1 サイクルより短いので、線を直接つないでも読み書きできません。そこで、USB の信号は FT232H に任せ、PIO は FT232H と 8 ビットずつやりとりします。

<img src="img/2_fast.webp" alt="100 MB を送る時間の比較。内蔵の USB は 82.2 秒、FT232H と PIO は 4.0 秒" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/hsusb/#fast)

どちらも計算上の上限です。内蔵 USB は、1 ミリ秒に 64 バイトを 19 回で計算しています。FT232H は、線の上の速さです。

## クロックは、こちらが出す

FT1248 は、FT232H が持つ通信のモードです。マイコンがクロックを出し、FT232H は合わせて動きます。最初に命令を 1 つ送ると、あとはクロック 1 回で 1 バイトです。1 バイトごとに、FT232H が MISO の線で返事をします。

<img src="img/3_wave.webp" alt="途中で受け取られなかった「B」を、もう一度命令から送り直す波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/hsusb/#wave)

## PC が忙しいときは、待つ

FT232H の中には、1024 バイトの置き場があります。PC が取りに来ないと、毎秒 25 メガバイトなら 41 マイクロ秒で満杯です。満杯のときに出した 1 バイトは、受け取られません。PIO はそのバイトを覚えていて、受け取られるまで送り直します。

<img src="img/4_busy.webp" alt="PC が忙しく、FT232H の置き場が 1024 バイトで満杯になり、RP2350 が送り直している図" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/hsusb/#busy)

約 5 万分の 1 の速さで動かしています。

## ステートマシンは 1 つ

書くプログラムは 13 命令、読むプログラムは 17 命令です。合わせて 30 命令で、PIO 1 ブロックの 32 命令に収まります。

- <b>1 バイトは 6 サイクル</b> クロックを 1 にして 3 サイクル、0 にして 3 サイクル。150 MHz なら、クロックは 25 MHz です。
- <b>返事を見て分かれる</b> クロックが下がった後に、`jmp pin` で MISO を見ます。1 なら受け取られていないので、同じバイトを送り直します。
- <b>なければ止まる</b> 送るデータが切れたら、クロックを止めて待ちます。FT232H は、次のクロックまで待ってくれます。
- <b>運ぶのは DMA</b> CPU が次の 32 KB を作る間に、DMA が前の 32 KB を PIO へ渡します。

## 配線

秋月電子の [FT232HL ハイスピード USB シリアル変換モジュール](https://akizukidenshi.com/catalog/g/g106503/)（AE-FT232HL、1,680 円、2026 年 12 月に確認）を使います。

<img src="img/5_wire.webp" alt="GP32 から 39 を AD0 から AD7 へ、GP40 を AC0、GP41 を AC1、GP42 を AC2、GND どうしをつなぐ。GP43 は 1 キロオームと LED を通して GND へ" width="760">

- 線は 10 cm 以下にし、長さをそろえます。GND は 2 本つなぎます。
- ボードとモジュールは、それぞれの USB で PC につなぎます。3.3 V と 5 V は、つなぎません。
- モジュールの JP3 と JP4 がつながっていることを確かめます。USB の電気で動かすための設定です。

### 先に、モジュールの設定を書き換える

買ったままのモジュールは、UART に変換するモードです。<b>線をつなぐ前に</b>、FTDI の無料ソフト FT_PROG（Windows）で、モジュールの中の EEPROM を書き換えます。

|  |  |
|---|---|
| Port A | Hardware を <b>FT1248</b>に、Driver を <b>D2XX</b>に |
| FT1248 Settings | クロックは、休みのとき <b>Low</b>（初めは High） |
|  | ビットの順は <b>LSB</b> から（初めのまま） |
|  | フローコントロールは<b>有効</b>（初めは無効） |
| さわらない所 | Vendor ID と Product ID。変えると、PC がモジュールを見つけられなくなります |

書き込んだら、モジュールの USB を抜き差しします。項目の名前は、FT_PROG の版によって少し違うことがあります。

## プログラム

1. モジュールの設定を書き換え、線をつなぎます。
2. 下のファイルを同じフォルダーに置き、Pico SDK 2.3.0 と[RP2350Bボードの設定](https://www.one-light.jp/product/rp2350b/#start)でビルドして、ボードに書き込みます。
3. PC で `pip install ftd2xx numpy` を実行し、`python pc.py` で始めます。LED が 3 回点滅し、クロックを 6.25、12.5、25 MHz と上げながら、速さと誤りの数を表示します。誤りが出たら、そこで止まります。

### [ft1248.pio](ft1248.pio)

```asm
; FT1248: FT232H と 8 ビットずつやりとりする。クロックはこちらが出す
; 1 バイトは 6 サイクル。150 MHz なら SCLK は 25 MHz で、毎秒 25 メガバイト
; データは SCLK が上がるときに変え、下がった後に返事 (MISO) を見る

.program ft1248_write
.side_set 2                         ; ビット 0 = SCLK、ビット 1 = SS_n (0 で選ぶ)
    out x, 8            side 2      ; 最初の 1 バイトが来るまで待つ
command:
    mov pins, null      side 0 [2]  ; FT232H を選ぶ。線はまだ放しておく
    mov pindirs, ~null  side 1 [2]  ; 命令 0x00 = 書く
    nop                 side 0 [2]
    mov pindirs, null   side 1 [2]  ; 向きを変えるための 1 回
    mov pindirs, ~null  side 0
    jmp pin full        side 0 [1]  ; MISO が 1 なら、空きがない
.wrap_target
    mov pins, x         side 1 [2]  ; 1 バイト出す
    nop                 side 0      ; FT232H が読む
    jmp pin full        side 0      ; MISO が 1 なら、受け取られなかった
    out x, 8            side 0      ; 次の 1 バイト。なければ、クロックを止めて待つ
.wrap
full:                               ; x に残っている同じバイトを、もう一度送る
    mov pindirs, null   side 2 [7]
    jmp command         side 2 [7]

.program ft1248_read
.side_set 2
    out x, 32           side 2      ; 読む数 - 1
    out pins, 8         side 0 [2]  ; 命令 0x40 = 読む
    mov pindirs, ~null  side 1 [2]
    nop                 side 0 [2]
    mov pindirs, null   side 1 [2]  ; ここから先は、FT232H が線を使う
    nop                 side 0
    jmp pin stop        side 0      ; MISO が 1 なら、空っぽ
    jmp first           side 0
more:
    nop                 side 0
    jmp pin stop        side 0      ; MISO が 1 なら、もうない
    in pins, 8          side 0
first:
    jmp x-- more        side 1 [2]
    nop                 side 0
    jmp pin stop        side 0      ; 最後の 1 バイト
    in pins, 8          side 0
stop:
    nop                 side 2
public done:
    jmp done            side 2
```

### [main.c](main.c)

```c
// PIO で高速 USB デバイス。PC の命令で LED をつけ、送る速さと受ける速さを測る
#include <stdio.h>
#include "pico/stdlib.h"
#include "ft1248.h"

#define PIN_LED 43
#define WORDS 8192                                  // 32 KB を 2 つ、交互に使う

typedef struct { uint32_t op, arg; } packet;        // PC からの命令も、返事も 8 バイト

static uint32_t buf[2][WORDS];

static void reply(uint32_t op, uint32_t value) {
  static packet p;
  p = (packet){op, value};
  ft_write_begin();
  ft_write(&p, sizeof p);
  ft_write_end();
}

static void send_numbers(uint32_t bytes) {          // 0、1、2、3… を 4 バイトずつ送る
  uint32_t v = 0;
  ft_write_begin();
  for (uint k = 0; bytes; k ^= 1) {                 // 片方を DMA が送る間に、もう片方を作る
    uint32_t n = MIN(bytes, sizeof buf[0]);
    for (uint32_t *p = buf[k], *end = p + (n + 3) / 4; p < end;) *p++ = v++;
    ft_write(buf[k], n);
    bytes -= n;
  }
  ft_write_end();
}

static uint32_t receive_numbers(uint32_t bytes) {   // 同じ並びを受け取り、違っていた数を返す
  uint32_t v = 0, bad = 0;
  while (bytes) {
    uint32_t n = MIN(bytes, sizeof buf[0]);
    ft_read_all(buf[0], n);
    for (uint32_t i = 0; i < n / 4; i++) bad += buf[0][i] != v++;
    bytes -= n;
  }
  return bad;
}

int main(void) {
  stdio_init_all();
  gpio_init(PIN_LED);
  gpio_set_dir(PIN_LED, GPIO_OUT);
  ft_init();
  printf("FT1248 ready\n");

  for (;;) {
    packet p;
    ft_read_all(&p, sizeof p);
    switch (p.op) {
      case 'L':                                     // LED
        gpio_put(PIN_LED, p.arg & 1);
        reply('L', p.arg & 1);
        break;
      case 'R':                                     // ボードから PC へ
        send_numbers(p.arg);
        break;
      case 'W':                                     // PC からボードへ
        reply('W', receive_numbers(p.arg));
        break;
      case 'D':                                     // 速さを変える (返事は、前の速さで送る)
        reply('D', p.arg);
        ft_set_div(MAX(p.arg, 1u));
        break;
      default:
        reply('?', p.op);
    }
  }
}
```

### [pc.py](pc.py)

```python
# PC 側。LED を 3 回点滅させ、送る速さと受ける速さを測る
# 準備: pip install ftd2xx numpy
import struct, time
import ftd2xx, numpy as np

SIZE = 64 * 1024 * 1024                 # 測るときに送る量

dev = ftd2xx.open(0)
dev.setTimeouts(5000, 5000)
dev.setLatencyTimer(1)                  # 短い返事を、1 ミリ秒で受け取る
dev.setUSBParameters(65536, 65536)      # 64 KB ずつまとめて運ぶ
dev.purge(3)                            # 前の残りを捨てる

def read(n):
    data = bytearray()
    while len(data) < n:
        part = dev.read(min(n - len(data), 1 << 20))
        if not part:
            raise SystemExit(f"{n} バイトのうち {len(data)} バイトで止まりました")
        data += part
    return data

def command(op, arg=0):
    dev.write(struct.pack("<II", ord(op), arg))

def ask(op, arg=0):
    command(op, arg)
    got, value = struct.unpack("<II", read(8))
    if got != ord(op):
        raise SystemExit("返事が違います。配線と EEPROM の設定を確かめてください")
    return value

for i in range(6):
    ask("L", 1 - i % 2)
    time.sleep(0.25)

want = np.arange(SIZE // 4, dtype="<u4")
for div in (4, 2, 1):                   # 遅いほうから試す
    ask("D", div)
    t = time.perf_counter()
    command("R", SIZE)
    data = read(SIZE)
    up = SIZE / (time.perf_counter() - t) / 1e6
    bad_up = np.count_nonzero(np.frombuffer(data, "<u4") != want)
    t = time.perf_counter()
    command("W", SIZE)
    for part in np.split(want, 64):     # 1 MB ずつ送る
        dev.write(part.tobytes())
    _, bad_down = struct.unpack("<II", read(8))
    down = SIZE / (time.perf_counter() - t) / 1e6
    print(f"SCLK {25 / div:5.2f} MHz  ボード → PC {up:5.1f} MB/s (誤り {bad_up})"
          f"  PC → ボード {down:5.1f} MB/s (誤り {bad_down})")
    if bad_up or bad_down:
        ask("D", 4)                     # 誤りが出たら、遅い設定に戻して終わる
        break
```

- [ft1248.c](ft1248.c)（PIO と DMA の準備、読む・書く）
- [ft1248.h](ft1248.h)
- [CMakeLists.txt](CMakeLists.txt)

<b>実機では未確認です。</b> <b>この例は、同じソースを RISC-V 用にビルドし、PC 上の模擬実行で動かして確かめました。</b> PIO と DMA を 1 サイクルずつ動かし、相手の FT232H は、FTDI の資料の波形をもとに作りました。LED、両方向の転送、端数の長さ、PC が忙しいときの送り直しが、誤りなく通りました。Arm 用は、ビルドまでです。

模擬実行での速さは、ボードから PC へ毎秒約 24 メガバイト、PC からボードへ約 18 メガバイトでした。実際の速さは PC によっても変わります。試作品で測ってからお知らせします。

## 使う前に知っておきたいこと

- <b>FT232H が返事をするまでの時間は、資料に書かれていません。</b> 模擬実行では、2〜15 ナノ秒なら 25 MHz で動き、18 ナノ秒では止まりました。実物で誤りが出るときは、クロックを 12.5 MHz に下げます。
- <b>FT232H の上限の 30 MHz には、上げていません。</b> 1 バイトを 5 サイクルに縮めると 30 MHz になりますが、返事が 9 ナノ秒かかる条件の模擬実行では、止まりました。
- <b>ビットの順の設定が、命令にも効くかは未確認です。</b> 資料には、データの順だけが書かれています。返事がまったく来ないときは、ここを疑います。
- <b>送ると受けるは、同時にはできません。</b> 8 本の線を、両方で使うためです。
- <b>PC からは、専用のドライバー（D2XX）で使います。</b> キーボードやカメラのような、別の USB 機器に見せることはできません。
