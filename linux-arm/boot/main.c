// Linux の前に動く起動プログラム。クロック、UART、1 us の刻みを用意して、カーネルへ移る
#include "pico/stdlib.h"
#include "hardware/structs/m33.h"
#include "hardware/structs/nvic.h"
#include "hardware/structs/systick.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#if PICO_PSRAM_SIZE_BYTES
#include "hardware/psram.h"

#define PSRAM_RAW 0x15000000u           // キャッシュを通さない PSRAM の番地

// PSRAM の番地の線を 1 本ずつ試す。書いた値が別の場所に出たら、配線か速さがおかしい
static bool psram_test(void) {
  volatile uint32_t *p = (volatile uint32_t *)PSRAM_RAW;
  uint32_t n = PICO_PSRAM_SIZE_BYTES / 4;
  p[0] = 0x5a5aa5a5;
  for (uint32_t i = 1; i < n; i <<= 1) p[i] = ~i * 0x01010101u;
  for (uint32_t i = 1; i < n; i <<= 1) if (p[i] != ~i * 0x01010101u) return false;
  return p[0] == 0x5a5aa5a5;
}
#endif

#define DTB_ADDR     0x1003f000u
#define KERNEL_ADDR  0x10040000u        // カーネルは、フラッシュに置いたまま動かす

int main(void) {
  // クロックと 1 us の刻みは、main より前に Pico SDK が用意している
  uart_init(uart0, 115200);
  gpio_set_function(0, UART_FUNCSEL_NUM(uart0, 0));
  gpio_set_function(1, UART_FUNCSEL_NUM(uart0, 1));
  uart_puts(uart0, "\r\nRP2350 (Arm) boot\r\n");

  if (*(io_ro_32 *)DTB_ADDR != 0xedfe0dd0 || *(io_ro_32 *)KERNEL_ADDR == ~0u) {
    uart_puts(uart0, "カーネルがありません\r\n");
    while (true) tight_loop_contents();
  }
#if PICO_PSRAM_SIZE_BYTES
  // RP2350Bボード: Linux は PSRAM で動く。使えるようにする所は、main より前に Pico SDK が済ませている
  if (psram_get_size() < PICO_PSRAM_SIZE_BYTES || !psram_test()) {
    uart_puts(uart0, "PSRAM 8 MB が使えません\r\n");
    while (true) tight_loop_contents();
  }
  uart_puts(uart0, "PSRAM 8 MB OK\r\n");
  gpio_init(6); gpio_init(7);           // LED。Linux はピンの設定を変えないので、ここで用意する
  gpio_init(16); gpio_pull_up(16);      // ボタン
#endif
  uart_tx_wait_blocking(uart0);

  // SDK が変えた所を、電源を入れた直後の状態に戻す
  save_and_disable_interrupts();
  systick_hw->csr = 0;
  for (int i = 0; i < 2; i++) nvic_hw->icer[i] = ~0u, nvic_hw->icpr[i] = ~0u;
  // 割り込みの優先度を 0 (一番強い) に戻す。SDK は 0x80 にし、Linux 6.15 の NVIC ドライバーは
  // 番地を 0x100 ずれて書くので戻せない。0x80 のままだと、時計の割り込みが SVC に負けて止まる
  for (int i = 0; i < 16; i++) *(io_rw_32 *)(PPB_BASE + M33_NVIC_IPR0_OFFSET + i * 4) = 0;
  // LDREX/STREX は、コアの中だけで判定させる。外に出すと、SRAM 以外では必ず失敗する
  // CPU の中のレジスターには、SDK の hw_clear_bits が使う別名の番地がないので、ふつうに読み書きする
  m33_hw->actlr &= ~M33_ACTLR_EXTEXCLALL_BITS;
  m33_hw->cpacr = 0;                    // このカーネルは FPU を使わない
  m33_hw->fpccr = 0;                    // 割り込みのたびに FPU の値を積むのも止める
  __dsb();
  __isb();

  pico_default_asm_volatile(
    "movs r3, #0\n"
    "msr control, r3\n"                 // 特権モード、MSP、FPU の跡なし
    "msr msplim, r3\n"
    "msr psplim, r3\n"
    "msr basepri, r3\n"
    "isb\n"
    "movs r0, #0\n"                     // Linux の約束: r0 = 0、r1 = 機種の番号 (使わない)、r2 = デバイスツリー
    "mvns r1, r0\n"
    "mov r2, %0\n"
    "bx %1\n"
    :: "l" (DTB_ADDR), "l" (KERNEL_ADDR | 1) : "r0", "r1", "r2", "r3");
  __builtin_unreachable();
}
