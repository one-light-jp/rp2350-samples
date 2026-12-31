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
void SVC_Handler(void); void PendSV_Handler(void); void SysTick_Handler(void);       // FreeRTOS の中にある
static SemaphoreHandle_t out_lock;
static TaskHandle_t reader;

// ファイルの先頭。Linux はこれを見て、コア 1 のプログラムかを確かめる
void c1_entry(void);
__attribute__((section(".header"), used)) static const struct {
  uint32_t magic, vectors, sp, entry; char name[16];
} header = {C1_MAGIC, (uint32_t)c1_vectors, (uint32_t)__stack, (uint32_t)c1_entry, C1_NAME};

void c1_entry(void) {
  for (uint32_t *p = __bss_start__; p < __bss_end__; p++) *p = 0;
  m33_hw->cpacr |= 0xfu << 20;                  // 小数の計算 (FPU) を使えるようにする
  m33_hw->shcsr |= 7u << 16;                    // 間違いの種類ごとの例外を使う
  __dsb(); __isb();
  out_lock = xSemaphoreCreateMutex();
  ((volatile uint8_t *)m33_hw->nvic_ipr)[SIO_IRQ_BELL] = 0x80;
  c1_run_us();
  app_main();
  vTaskStartScheduler();                        // ここからは、タスクだけが動く
  c1_panic("タスクを始めるメモリーがありません");
}

uint32_t c1_now_us(void) { return timer1_hw->timerawl; }

uint64_t c1_run_us(void) {                      // コア 1 が起きてからの時間
  static uint64_t t0; uint32_t h, l;
  do h = timer1_hw->timerawh, l = timer1_hw->timerawl; while (h != timer1_hw->timerawh);
  uint64_t t = (uint64_t)h << 32 | l;
  if (!t0) t0 = t;
  return t - t0;
}
void vApplicationIdleHook(void) { __wfi(); }

static void put(const char *s) {
  for (; *s && c1_box->out_head - c1_box->out_tail < C1_RING; s++) {
    c1_box->out[c1_box->out_head % C1_RING] = *s;
    __dmb();
    c1_box->out_head++;
  }
  sio_hw->doorbell_out_set = 1;
}

void c1_print(const char *s) {
  bool run = xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
  if (run) xSemaphoreTake(out_lock, portMAX_DELAY);
  put(s);
  if (run) xSemaphoreGive(out_lock);
}

// Linux からの呼び鈴。文字を待っているタスクを起こす
static void bell(void) {
  BaseType_t woken = pdFALSE;
  sio_hw->doorbell_in_clr = ~0u;
  if (reader) vTaskNotifyGiveFromISR(reader, &woken);
  portYIELD_FROM_ISR(woken);
}

void c1_getline(char *s, int size) {
  if (!reader) { reader = xTaskGetCurrentTaskHandle(); m33_hw->nvic_iser[0] = 1u << SIO_IRQ_BELL; }
  for (int n = 0;;) {
    while (c1_box->in_head == c1_box->in_tail) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    __dmb();
    char c = c1_box->in[c1_box->in_tail % C1_RING];
    __dmb();
    c1_box->in_tail++;
    sio_hw->doorbell_out_set = 1;               // 場所が空いたことを知らせる
    if (c != '\n' && c != '\r') { if (n < size - 1) s[n++] = c; continue; }
    if (n) { s[n] = 0; return; }
  }
}

// ---- 続けられなくなったとき。Linux に知らせて止まる
void c1_panic(const char *fmt, ...) {
  save_and_disable_interrupts();
  put(fmt); put("\n");
  while (true) __wfi();
}
void hard_assertion_failure(void) { c1_panic("Pico SDK の関数の使い方が正しくありません"); }
void __unhandled_user_irq(void) { c1_panic("受ける用意のない割り込みです"); }
void vApplicationMallocFailedHook(void) { c1_panic("FreeRTOS のメモリーが足りません"); }
void vApplicationStackOverflowHook(TaskHandle_t t, char *name) { put(name); c1_panic(": スタックが足りません"); }
static void bad(void) {                         // あふれは、CPU がその場で見つける。FreeRTOS も、タスクの切り替えのときに調べる
  if (m33_hw->cfsr & M33_CFSR_UFSR_STKOF_BITS) vApplicationStackOverflowHook(NULL, pcTaskGetName(NULL));
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) put(pcTaskGetName(NULL)), put(": ");
  c1_panic("コア 1 のプログラムが止まりました");
}

__attribute__((section(".vectors"), used)) void (*const c1_vectors[16 + 52])(void) = {
  (void (*)(void))__stack, c1_entry, bad, bad, bad, bad, bad, bad, 0, 0, 0, SVC_Handler, bad, 0, PendSV_Handler, SysTick_Handler,
  [16 + SIO_IRQ_BELL] = bell,
};
