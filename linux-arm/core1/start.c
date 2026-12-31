// コア 1 のプログラムの入り口と、Linux とのやり取り
#include <string.h>
#include "core1.h"
#include "hardware/regs/intctrl.h"
#include "hardware/regs/m33.h"
#include "hardware/structs/m33.h"
#include "hardware/structs/sio.h"
#include "hardware/structs/timer.h"
#ifndef C1_NAME
#define C1_NAME "core1"
#endif

extern uint32_t __bss_start__[], __bss_end__[], __stack[];
extern void (*const c1_vectors[])(void);
void c1_entry(void);

// ファイルの先頭。Linux はこれを見て、コア 1 のプログラムかを確かめる
__attribute__((section(".header"), used)) static const struct {
  uint32_t magic, vectors, sp, entry; char name[16];
} header = {C1_MAGIC, (uint32_t)c1_vectors, (uint32_t)__stack, (uint32_t)c1_entry, C1_NAME};

void c1_entry(void) {
  for (uint32_t *p = __bss_start__; p < __bss_end__; p++) *p = 0;
  m33_hw->cpacr |= 0xfu << 20;                  // 小数の計算 (FPU) を使えるようにする
  __dsb(); __isb();
  timer1_hw->inte = 1;
  m33_hw->nvic_iser[0] = 1u << TIMER1_IRQ_0 | 1u << SIO_IRQ_BELL;
  main();
  while (true) __wfi();
}

static void bad(void) { c1_print("コア 1 のプログラムが止まりました\n"); while (true) __wfi(); }
static void bell(void) { sio_hw->doorbell_in_clr = ~0u; }       // Linux からの呼び鈴。起きるだけでよい
static void alarm(void) { timer1_hw->intr = 1; }
__attribute__((section(".vectors"), used)) void (*const c1_vectors[16 + 32])(void) = {
  (void (*)(void))__stack, c1_entry, bad, bad, bad, bad, bad, bad, 0, 0, 0, bad, bad, 0, bad, bad,
  [16 + TIMER1_IRQ_0] = alarm, [16 + SIO_IRQ_BELL] = bell,
};

void __attribute__((noreturn)) c1_panic(const char *fmt, ...) { c1_print(fmt); c1_print("\n"); while (true) __wfi(); }      // Pico SDK が、続けられないときに呼ぶ
void hard_assertion_failure(void) { c1_panic("Pico SDK の関数の使い方が正しくありません"); }
void __unhandled_user_irq(void) { c1_panic("受ける用意のない割り込みです"); }

static bool has_input(void) { return c1_box->in_head != c1_box->in_tail; }

void c1_wait_us(uint32_t us) {
  uint32_t t0 = timer1_hw->timerawl;
  while (timer1_hw->timerawl - t0 < us) {
    uint32_t s = save_and_disable_interrupts();  // 確かめてから眠るまでの間の呼び鈴を、逃さない
    timer1_hw->alarm[0] = t0 + us;
    bool in = has_input();
    if (!in && timer1_hw->timerawl - t0 < us) __wfi();
    restore_interrupts(s);
    if (in) return;
  }
}

bool c1_getline(char *s, int size) {
  static char line[128]; static uint32_t n;
  while (has_input()) {
    __dmb();
    char c = c1_box->in[c1_box->in_tail % C1_RING];
    __dmb();
    c1_box->in_tail++;
    sio_hw->doorbell_out_set = 1;               // 場所が空いたことを知らせる
    if (c != '\n' && c != '\r') { if (n < sizeof line - 1) line[n++] = c; continue; }
    if (!n) continue;
    line[n] = 0; n = 0;
    strncpy(s, line, size); s[size - 1] = 0;
    return true;
  }
  return false;
}

void c1_print(const char *s) {
  for (; *s && c1_box->out_head - c1_box->out_tail < C1_RING; s++) {
    c1_box->out[c1_box->out_head % C1_RING] = *s;
    __dmb();
    c1_box->out_head++;
  }
  sio_hw->doorbell_out_set = 1;
}
