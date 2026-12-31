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
