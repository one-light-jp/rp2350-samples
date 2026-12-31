// コア 1 で動かすプログラムの土台。Linux がこのプログラムを SRAM に置き、コア 1 を起こす
//
// 約束: フラッシュ (0x10000000〜) と PSRAM (0x11000000〜) には触れない。Linux がフラッシュに書いている間は読めないため。
// 使ってよい物: SRAM の 0x20010000〜0x2007ffff、PIO、DMA、TIMER1、ピン (GP0、GP1、GP6、GP7、GP47 以外)
#ifndef CORE1_H
#define CORE1_H
#include <stdbool.h>
#include <stdint.h>
#include "hardware/sync.h"

#define C1_BOX_ADDR 0x20008000u         // Linux とのやり取りの場所
#define C1_MAGIC    0x31504331u         // "1CP1"
#define C1_RING     1024u

// kernel/core1-rp2350.c と同じ並び。head は書く側だけ、tail は読む側だけが変える
typedef struct {
  volatile uint32_t in_head, in_tail;   // Linux → コア 1
  volatile uint32_t out_head, out_tail; // コア 1 → Linux
  uint8_t in[C1_RING], out[C1_RING];
} c1_box_t;
#define c1_box ((c1_box_t *)C1_BOX_ADDR)

int main(void);
void c1_wait_us(uint32_t us);           // 眠って待つ。Linux から文字が届いたら、早めに戻る
bool c1_getline(char *s, int size);     // 1 行そろっていれば受け取る。なければ false
void c1_print(const char *s);           // Linux へ文字を送る。場所がなければ、残りは捨てる
#endif
