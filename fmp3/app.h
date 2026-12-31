// Pico 2 で TOPPERS/FMP3 を動かす: 2 つのコアと、コアの間を引っ越すタスク
#include <kernel.h>

#define STACK_SIZE 2048

// 優先度は、小さいほど先に動く
#define PRI_CMD  5      // 命令を読むタスク
#define PRI_WORK 10     // 仕事をするタスク

#ifndef TOPPERS_MACRO_ONLY
extern void led_init(EXINF exinf);
extern void cmd_task(EXINF exinf);
extern void home_task(EXINF exinf);
extern void move_task(EXINF exinf);
#endif
