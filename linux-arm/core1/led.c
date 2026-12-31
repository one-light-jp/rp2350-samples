// カラー LED (WS2812B) を、Linux の echo で光らせる。GP44 から 5 V への変換を通して、1 個目の DIN へ
//   echo fill 0 0 255 > /dev/core1      全部を青に (赤、緑、青の順。0〜255)
//   echo set 2 255 0 0 > /dev/core1     3 個目だけ赤に (0 から数える)
//   echo rainbow > /dev/core1           虹を流す。Linux が止まっている間も動き続ける
//   echo bright 80 > /dev/core1         明るさの上限 (初めは 40)
//   echo off > /dev/core1
//   echo status > /dev/core1; head -1 /dev/core1
#include <stdlib.h>
#include <string.h>
#include "core1.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/structs/timer.h"
#include "ws2812.pio.h"

#define PIN_LED 44
#define LEDS    8

static uint8_t rgb[LEDS][3];
static int bright = 40;
static bool rainbow;

// 送り終わってから線を 0.28 ミリ秒以上 0 にすると、LED が表示する。続けて送るときも、必ず空ける
static void show(void) {
  static uint32_t last;
  while (timer1_hw->timerawl - last < 700) tight_loop_contents();      // FIFO に残った 8 個分 (0.25 ミリ秒) と、合図の分
  for (int i = 0; i < LEDS; i++) {
    uint32_t r = rgb[i][0] * bright / 255, g = rgb[i][1] * bright / 255, b = rgb[i][2] * bright / 255;
    pio_sm_put_blocking(pio0, 0, g << 24 | r << 16 | b << 8);           // 緑、赤、青の順に送る
  }
  last = timer1_hw->timerawl;
}

static void wheel(uint8_t *c, int h) {          // 色の輪。h は 0〜767 で、赤 → 緑 → 青 → 赤
  h %= 768;
  int up = h % 256, a = h / 256;
  c[a] = 255 - up; c[(a + 1) % 3] = up; c[(a + 2) % 3] = 0;
}

static void led_init(void) {
  pio_set_gpio_base(pio0, 16);                  // GP16〜47 を使う
  uint off = pio_add_program(pio0, &ws2812_program);
  pio_sm_config c = ws2812_program_get_default_config(off);
  sm_config_set_sideset_pins(&c, PIN_LED);
  sm_config_set_out_shift(&c, false, true, 24); // 上のビットから 24 個送ったら、次の語へ
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  sm_config_set_clkdiv_int_frac8(&c, 15, 0);    // 150 MHz / 15 = 10 MHz。1 命令 = 100 ナノ秒
  pio_gpio_init(pio0, PIN_LED);
  pio_sm_set_consecutive_pindirs(pio0, 0, PIN_LED, 1, true);
  pio_sm_init(pio0, 0, off, &c);
  pio_sm_set_enabled(pio0, 0, true);
}

static int number(char **s) { int v = strtol(*s, s, 10); return v < 0 ? 0 : v > 255 ? 255 : v; }

static void command(char *s) {
  char *p = strchr(s, ' ');
  if (p) *p++ = 0; else p = s + strlen(s);
  if (!strcmp(s, "fill") || !strcmp(s, "off")) {
    int r = number(&p), g = number(&p), b = number(&p);                 // off は、数字がないので全部 0
    for (int i = 0; i < LEDS; i++) rgb[i][0] = r, rgb[i][1] = g, rgb[i][2] = b;
    rainbow = false;
  } else if (!strcmp(s, "set")) {
    int i = number(&p);
    if (i >= LEDS) { c1_print("番号は 0 から 7 です\n"); return; }
    for (int k = 0; k < 3; k++) rgb[i][k] = number(&p);
    rainbow = false;
  } else if (!strcmp(s, "rainbow")) rainbow = true;
  else if (!strcmp(s, "bright")) bright = number(&p);
  else if (!strcmp(s, "status")) c1_print(rainbow ? "led rainbow\n" : "led ok\n");
  else c1_print("fill、set、rainbow、bright、off、status が使えます\n");
}

int main(void) {
  char line[64];
  led_init();
  for (uint32_t t = 0;; t++) {
    while (c1_getline(line, sizeof line)) command(line);
    if (rainbow) for (int i = 0; i < LEDS; i++) wheel(rgb[i], t * 4 + i * 768 / LEDS);
    show();
    c1_wait_us(20000);                          // 次まで線が 0 のまま。これが「表示して」の合図になる
  }
}
