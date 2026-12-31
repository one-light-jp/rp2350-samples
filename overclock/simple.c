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
