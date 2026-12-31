// コア 1 で動かすプログラムの土台。Linux がこのプログラムを SRAM に置き、コア 1 を起こす。中では FreeRTOS が動く
//
// 約束: フラッシュ (0x10000000〜) と PSRAM (0x11000000〜) には触れない。Linux がフラッシュに書いている間は読めないため。
// 使ってよい物: SRAM の 0x20010000〜0x2007ffff、PIO、DMA、TIMER1、ピン (GP0、GP1、GP6、GP7、GP47 以外)
#ifndef CORE1_H
#define CORE1_H
#include <stdbool.h>
#include <stdint.h>
#include "hardware/sync.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#define C1_BOX_ADDR 0x20008000u         // Linux とのやり取りの場所
#define C1_MAGIC    0x31504331u         // "1CP1"
#define C1_RING     1024u
#define C1_LINE     64                  // 命令 1 行の長さ

// kernel/core1-rp2350.c と同じ並び。head は書く側だけ、tail は読む側だけが変える
typedef struct {
  volatile uint32_t in_head, in_tail;   // Linux → コア 1
  volatile uint32_t out_head, out_tail; // コア 1 → Linux
  uint8_t in[C1_RING], out[C1_RING];
} c1_box_t;
#define c1_box ((c1_box_t *)C1_BOX_ADDR)

void app_main(void);                    // タスクを作る。戻ると、FreeRTOS が動き始める
void c1_getline(char *s, int size);     // 1 行届くまで待つ。使うのは 1 つのタスクだけ
void c1_print(const char *s);           // Linux へ文字を送る。どのタスクからでもよい。場所がなければ、残りは捨てる
uint32_t c1_now_us(void);
void __attribute__((noreturn)) c1_panic(const char *fmt, ...);

// 名前、関数、スタック (バイト)、優先度 (大きいほど先。1〜7)
#define c1_task(name, fn, stack, prio) configASSERT(xTaskCreate(fn, name, (stack) / 4, NULL, prio, NULL) == pdPASS)
#endif
