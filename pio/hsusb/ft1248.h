// FT232H を FT1248 モード (8 ビット) で使う
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FT_DATA 32          // GP32〜39 = FT232H の AD0〜7
#define FT_SCLK 40          // AC0
#define FT_SS_N 41          // AC1
#define FT_MISO 42          // AC2

void ft_init(void);
void ft_set_div(uint32_t div);              // SCLK = 25 MHz / div
bool ft_readable(void);                     // PC から何か届いているか
size_t ft_read(void *buf, size_t max);      // 届いている分だけ読む。0 のこともある
void ft_read_all(void *buf, size_t n);      // n バイトそろうまで待つ

void ft_write_begin(void);
void ft_write(const void *buf, size_t n);   // 送り始めたら戻る。次に呼ぶまで buf を書き換えない
void ft_write_wait(void);                   // 前の ft_write の分を、読み終えるまで待つ
void ft_write_end(void);
