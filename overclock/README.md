# 禁断のオーバークロック

> [!CAUTION]
> **自己責任で使ってください。** 仕様の外の使い方です。ボードが壊れたり、計算を黙って間違えたりすることがあります。壊れても、補償できません。
>
> Pico 2 の実機（1 枚）では、1.15 V で 300 MHz まで計算が合いました。RP2350Bボードの実機では未確認です。

[ホームページ版](https://www.one-light.jp/product/rp2350b/overclock/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="CPU が赤く光って煙を出し、クロックのメーターの針が上がっている絵。下に「自己責任」の看板" width="420">

## 自己責任です

このページの内容を試した結果、ボードやつないだ機器が壊れても、データが消えても、有限会社ワンライトは補償できません。

- <b>壊れることがあります。</b> 電圧を上げすぎると、RP2350 は元に戻りません。
- <b>寿命が縮むことがあります。</b> すぐに壊れなくても、熱と電圧で少しずつ傷みます。
- <b>黙って計算を間違えることがあります。</b> 止まってくれるとは限りません。
- <b>製品や、人の安全にかかわる物には使わないでください。</b> モーターやヒーターをつないだまま試すのも、やめてください。

## どこからが禁断？

150 MHz は、熱い場所でも、電圧が低くても、どの 1 個でも動くように決めた値です。ふつうの部屋なら余裕があります。その余裕を使うのが、オーバークロックです。怖いのは、クロックよりも電圧です。

<img src="img/2_meter.webp" alt="300 MHz、1.20 V のときの目盛り。推奨の範囲の外で、熱はふつうの 2.4 倍" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/overclock/#meter)

1.16 V と 1.21 V は、RP2350 のデータシートの値です。熱は、クロックと、電圧の 2 乗に比例するとして計算した目安です。

### 1.3 V で 420 MHz、という報告もあります

[Pimoroni の記事](https://learn-new.pimoroni.com/article/overclocking-the-pico-2)では、1 枚の Pico 2 が 1.1 V で 312 MHz、1.3 V で 420 MHz まで動いています。ただし、1.3 V は、壊れることがあると書かれた 1.21 V を超えています。ほかの 1 枚で同じように動く保証も、長く使える保証もありません。

## 順番を守る

電圧が低いままクロックだけ上げると、その瞬間に止まることがあります。上げるときと戻すときで、順番が逆です。

- <b>1. 電圧を上げる</b> `vreg_set_voltage()` で 1.15 V に。推奨の範囲の中です。
- <b>2. 少し待つ</b> 電圧が落ち着くまで、10 ミリ秒ほど待ちます。
- <b>3. クロックを上げる</b> `set_sys_clock_khz()` で切り替えます。作れない値もあります。
- <b>4. まわりを合わせる</b> PSRAM の速さを計算し直し、UART や PWM の準備は、この後にします。
- <b>戻すとき</b> クロックを 150 MHz に戻してから、電圧を 1.10 V に戻します。

## 速くなるのは、CPU だけではない

クロックは、水晶の 12 MHz を PLL で何倍かにし、割って作ります。同じクロックで動く部品は、いっしょに速くなります。

<img src="img/3_calc.webp" alt="300 MHz にしたときの、PLL、フラッシュ、PSRAM、UART などの速さの表" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/overclock/#calc)

フラッシュの分周は、ふつうの作り方なら起動時に 3 になります。`PICO_EMBED_XIP_SETUP=1` を付けたときだけ、ボードの設定の 2 が使われます。

## プログラム

### まずは、いちばん短い形（simple.c）

200 MHz、1.15 V で動かします。自分のプログラムでは、初めの 5 つの手順をまねします。

```c
// 自分のプログラムに入れるときの、いちばん短い形。200 MHz で動かす
// 自己責任で使ってください。150 MHz を超える動作は、RP2350 の仕様の外です
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include "hardware/vreg.h"
#if PICO_PSRAM_SIZE_BYTES
#include "hardware/psram.h"
#endif

int main(void) {
  vreg_set_voltage(VREG_VOLTAGE_1_15);          // 1. 先に電圧
  sleep_ms(10);                                 // 2. 落ち着くまで待つ
  set_sys_clock_khz(200000, true);              // 3. クロック。作れない値なら、ここで止まる
#if PICO_PSRAM_SIZE_BYTES
  psram_configure_params(PICO_DEFAULT_PSRAM_MAX_FREQ,          // 4. PSRAM の速さを計算し直す
                         PICO_DEFAULT_PSRAM_MAX_SELECT, PICO_DEFAULT_PSRAM_MIN_DESELECT);
  uint32_t irq = save_and_disable_interrupts();
  psram_reinitialize();                         //    計算した速さを、PSRAM の回路に反映する
  restore_interrupts(irq);
#endif
  stdio_init_all();                             // 5. UART、SPI、PWM、PIO の準備は、必ずこの後

  for (;;) {
    printf("clk_sys %lu MHz、clk_peri %lu MHz\n", (unsigned long)clock_get_hz(clk_sys) / MHZ,
           (unsigned long)clock_get_hz(clk_peri) / MHZ);
    sleep_ms(1000);
  }
}
```

### 上限を探す（main.c）

2 つのコアで計算しながら、10 MHz ずつ 300 MHz まで上げます。USB シリアルの画面で `y` を押すと始まります。次のどれかで終わり、150 MHz に戻ります。

- 計算の答えが、150 MHz のときと違った
- チップの温度が 60 ℃ を超えた
- 4 秒間返事がなくなった（ウォッチドッグで再起動し、止まった値を表示します）

```c
// 禁断のオーバークロック: クロックを少しずつ上げて、計算が合う上限を探す
// 自己責任で使ってください。150 MHz を超える動作は、RP2350 の仕様の外です
#include <assert.h>
#include <stdio.h>
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"

#define VOLTAGE   VREG_VOLTAGE_1_15     // コアの電圧。推奨は 1.16 V まで
#define MAX_MHZ   300                   // ここまで試したら終わる
#define STEP_MHZ  10
#define MAX_TEMP  60.0f                 // これより熱くなったら終わる (℃)

static_assert(VOLTAGE <= VREG_VOLTAGE_1_20, "絶対最大定格の 1.21 V を超えます");

#ifndef REPEAT
#define REPEAT 600                      // 1 回の計算の量
#endif
#define WORDS 4096
#define MARK  0x0c10cced                // 「上げている途中」の印

static uint32_t mem[2][WORDS];

static uint32_t work(uint core) {       // メモリー、掛け算、小数の計算を混ぜて、答えを 1 つ出す
  uint32_t x = 2463534242u + core, sum = 0;
  float f = 1.0f;
  for (int r = 0; r < REPEAT; r++) {
    for (int i = 0; i < WORDS; i++) {
      x ^= x << 13, x ^= x >> 17, x ^= x << 5;
      mem[core][i] = x;
    }
    for (int i = 0; i < WORDS; i++) sum = (sum << 5 | sum >> 27) + mem[core][i] * 2654435761u;
    f = f * 1.0001f + (float)(sum & 255) * 0.001f;
    if (f > 1000.0f) f *= 0.001f;
  }
  return sum ^ (uint32_t)(f * 1000.0f);
}

static void core1_main(void) {
  for (;;) {
    multicore_fifo_pop_blocking();
    multicore_fifo_push_blocking(work(1));
  }
}

static uint32_t run(uint32_t *us) {     // 2 つのコアで同時に計算し、かかった時間も測る
  absolute_time_t t = get_absolute_time();
  multicore_fifo_push_blocking(0);
  uint32_t a = work(0), b = multicore_fifo_pop_blocking();
  *us = (uint32_t)absolute_time_diff_us(t, get_absolute_time());
  return a ^ (b << 1 | b >> 31);
}

static float temperature(void) {        // チップの中の温度計。数℃ の誤差がある
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) sum += adc_read();
  return 27.0f - (sum / 64 * 3.3f / 4096 - 0.706f) / 0.001721f;
}

static void back_to_normal(void) {      // 戻すときは、クロックが先、電圧が後
  set_sys_clock_khz(150000, true);
  vreg_set_voltage(VREG_VOLTAGE_DEFAULT);
}

static void challenge(void) {
  uint32_t base, us, best = 150;
  uint32_t answer = run(&base);         // 150 MHz での答えを、正解にする
  printf("150 MHz  %.1f C  正解 %08lx\n", temperature(), (unsigned long)answer);

  vreg_set_voltage(VOLTAGE);            // 上げるときは、電圧が先、クロックが後
  sleep_ms(10);
  watchdog_enable(4000, true);          // 4 秒返事がなければ、自動で再起動する

  for (uint32_t mhz = 150 + STEP_MHZ; mhz <= MAX_MHZ; mhz += STEP_MHZ) {
    uint vco, d1, d2;
    if (!check_sys_clock_khz(mhz * 1000, &vco, &d1, &d2)) continue;   // PLL で作れない値は飛ばす
    printf("%lu MHz  ", (unsigned long)mhz);
    stdio_flush();
    watchdog_hw->scratch[0] = MARK;     // 止まったときのために、試す値を残しておく
    watchdog_hw->scratch[1] = mhz;
    watchdog_update();
    set_sys_clock_pll(vco, d1, d2);
    uint32_t got = run(&us);
    float temp = temperature();
    printf("%.1f C  速さ %.2f 倍  %s\n", temp, (float)base / us, got == answer ? "OK" : "計算が違う");
    if (got != answer) break;
    best = mhz;
    if (temp > MAX_TEMP) {
      printf("熱いので、ここでやめます\n");
      break;
    }
  }
  back_to_normal();
  watchdog_disable();
  watchdog_hw->scratch[0] = 0;
  printf("最後に通ったのは %lu MHz。150 MHz に戻しました\n", (unsigned long)best);
}

int main(void) {
  bool stopped = watchdog_enable_caused_reboot() && watchdog_hw->scratch[0] == MARK;
  watchdog_hw->scratch[0] = 0;
  vreg_set_voltage(VREG_VOLTAGE_DEFAULT);       // 電圧は、再起動しても残ることがある
  stdio_init_all();
  while (!stdio_usb_connected()) sleep_ms(100);
  sleep_ms(500);
  adc_init();
  adc_set_temp_sensor_enabled(true);
  adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
  multicore_launch_core1(core1_main);

  if (stopped) printf("\n%lu MHz で止まったので、再起動しました\n", (unsigned long)watchdog_hw->scratch[1]);
  for (;;) {
    printf("\n禁断のオーバークロック。自己責任で始めるなら y を押す\n");
    while (getchar() != 'y') tight_loop_contents();
    challenge();
  }
}
```

3 つのファイルを同じフォルダーに置き、Pico SDK 2.3.0 と[RP2350Bボードの設定](https://www.one-light.jp/product/rp2350b/#start)でビルドします。電圧を 1.25 V 以上に書き換えると、ビルドが止まります。1.21 V を超えないための歯止めです。

最後に通った値は、その日、その温度での限界です。ふだん使うなら、そこから 1 割以上下げてください。それでも、保証はありません。

<b>Pico 2 の実機で動きました（2027 年 1 月 1 日、1 枚）。</b>1.15 V で、プログラムの上限の 300 MHz まで、2 回とも計算が全部合いました。速さは 150 MHz の 2.03 倍、チップの中の温度計で約 24 ℃ でした。ほかの個体でも同じとは限りません。計算が違う、固まる、熱くなる、の 3 つの場合に正しく戻ることは、偽の SDK をつないだ PC 上での確認までです。<b>RP2350Bボードが何 MHz まで動くかは、まだ測っていません。</b>

## 動かなくなったら

クロックと電圧の設定は、電源を切ると消えます。まず電源を抜いてください。

電源を入れるたびに止まるときは、プログラムが起動してすぐにクロックを上げています。BOOTSEL（SW1）を押したまま電源を入れると、そのプログラムは動きません。別の UF2 を書き込めば戻ります。それでも PC に見えないときは、壊れているかもしれません。

### つまずきやすい所

- <b>UART の文字が化ける。</b> `set_sys_clock_khz()` を呼ぶと、UART と SPI のもとの時計（clk_peri）は 48 MHz に変わります。UART の準備は、その後にします。SPI の上限も 24 MHz に下がります。
- <b>PIO や PWM の速さが変わる。</b> どちらも CPU と同じクロックで動きます。分周は、数字を直接書かず、`clock_get_hz(clk_sys)` から計算します。
- <b>PSRAM の中身が壊れる。</b> PSRAM の速さは、起動時のクロックで決めています。上げた後に `psram_configure_params()` で計算し直し、`psram_reinitialize()` で反映します。もう 1 つのコアを動かす前に済ませます。
- <b>電圧を上げたのに、動かない。</b> RP2350 の中の電源は、200 mA までです。それを超えると、電圧が下がります。
- <b>温度計は、数 ℃ ずれます。</b> 60 ℃ は目安です。触って熱いと感じたら、やめてください。

### 上げる前に、できること

仕事を[2 つのコアで分ける](https://www.one-light.jp/product/rp2350b/multicore/split/)と、150 MHz のまま速くなります。時間に厳しい信号は、[PIO](https://www.one-light.jp/product/rp2350b/pio/all/) に任せられます。[フラッシュやメモリーの待ち](https://www.one-light.jp/product/rp2350b/multicore/limits/)が原因なら、クロックを上げてもあまり変わりません。
