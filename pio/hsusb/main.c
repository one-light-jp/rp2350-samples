// PIO で高速 USB デバイス。PC の命令で LED をつけ、送る速さと受ける速さを測る
#include <stdio.h>
#include "pico/stdlib.h"
#include "ft1248.h"

#define PIN_LED 43
#define WORDS 8192                                  // 32 KB を 2 つ、交互に使う

typedef struct { uint32_t op, arg; } packet;        // PC からの命令も、返事も 8 バイト

static uint32_t buf[2][WORDS];

static void reply(uint32_t op, uint32_t value) {
  static packet p;
  p = (packet){op, value};
  ft_write_begin();
  ft_write(&p, sizeof p);
  ft_write_end();
}

static void send_numbers(uint32_t bytes) {          // 0、1、2、3… を 4 バイトずつ送る
  uint32_t v = 0;
  ft_write_begin();
  for (uint k = 0; bytes; k ^= 1) {                 // 片方を DMA が送る間に、もう片方を作る
    uint32_t n = MIN(bytes, sizeof buf[0]);
    for (uint32_t *p = buf[k], *end = p + (n + 3) / 4; p < end;) *p++ = v++;
    ft_write(buf[k], n);
    bytes -= n;
  }
  ft_write_end();
}

static uint32_t receive_numbers(uint32_t bytes) {   // 同じ並びを受け取り、違っていた数を返す
  uint32_t v = 0, bad = 0;
  while (bytes) {
    uint32_t n = MIN(bytes, sizeof buf[0]);
    ft_read_all(buf[0], n);
    for (uint32_t i = 0; i < n / 4; i++) bad += buf[0][i] != v++;
    bytes -= n;
  }
  return bad;
}

int main(void) {
  stdio_init_all();
  gpio_init(PIN_LED);
  gpio_set_dir(PIN_LED, GPIO_OUT);
  ft_init();
  printf("FT1248 ready\n");

  for (;;) {
    packet p;
    ft_read_all(&p, sizeof p);
    switch (p.op) {
      case 'L':                                     // LED
        gpio_put(PIN_LED, p.arg & 1);
        reply('L', p.arg & 1);
        break;
      case 'R':                                     // ボードから PC へ
        send_numbers(p.arg);
        break;
      case 'W':                                     // PC からボードへ
        reply('W', receive_numbers(p.arg));
        break;
      case 'D':                                     // 速さを変える (返事は、前の速さで送る)
        reply('D', p.arg);
        ft_set_div(MAX(p.arg, 1u));
        break;
      default:
        reply('?', p.op);
    }
  }
}
