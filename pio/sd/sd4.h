#pragma once
#include <stdbool.h>
#include <stdint.h>

// CLK と CMD は好きなピン、DAT0〜3 は続きの 4 本
#define SD_CLK   2
#define SD_CMD   3
#define SD_DAT0  4

bool sd_init(void);                                        // カードを使えるようにする
bool sd_read(uint32_t block, void *buf, uint32_t n);        // 512 バイト × n を読む
bool sd_write(uint32_t block, const void *buf, uint32_t n); // 512 バイト × n を書く
extern uint32_t sd_clock_hz;                               // 今の CLK の速さ
