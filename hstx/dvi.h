// HSTX で、テレビやディスプレイに映す（DVI、640×480、毎秒 60 画面）
#pragma once
#include <stdint.h>

#define DVI_W 320       // 絵の大きさ。縦も横も 2 倍に拡大して送る
#define DVI_H 240

#define RGB(r, g, b) ((uint16_t)(((r) & 0xf8) << 8 | ((g) & 0xfc) << 3 | (b) >> 3))    // 0〜255 の 3 色を 16 ビットに

void dvi_start(void);           // 映し始める。クロックが 126 MHz に変わる
uint16_t *dvi_back(void);       // 今、映っていない方の絵。ここに描く
void dvi_flip(void);            // 描いた絵に切り替える。切り替わるまで待つ
