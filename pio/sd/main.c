// SD カードを 4 ビットモードで読み書きして、速さを測る
#include <stdio.h>
#include "pico/stdlib.h"
#include "sd4.h"

#define BLOCKS 128                          // 1 回に 64 KB
#define LOOPS  128                          // 合わせて 8 MB
static uint32_t buf[BLOCKS * 128];

int main(void) {
  stdio_init_all();
  while (true) {
    printf("カードを入れて、r (読む) か w (読んで同じ内容を書く) を押してください\n");
    int c = getchar();
    if (c != 'r' && c != 'w') continue;
    if (!sd_init()) { printf("カードを使えません\n"); continue; }
    printf("CLK %.1f MHz\n", sd_clock_hz / 1e6);

    uint64_t t_read = 0, t_write = 0;
    bool ok = true;
    for (int i = 0; i < LOOPS && ok; i++) {
      uint64_t t = time_us_64();
      ok = sd_read(i * BLOCKS, buf, BLOCKS);
      t_read += time_us_64() - t;
      if (ok && c == 'w') {
        t = time_us_64();
        ok = sd_write(i * BLOCKS, buf, BLOCKS);
        t_write += time_us_64() - t;
      }
    }
    if (!ok) { printf("途中で失敗しました\n"); continue; }
    double bytes = 512.0 * BLOCKS * LOOPS;
    printf("読む %.1f MB/s\n", bytes / t_read);
    if (c == 'w') printf("書く %.1f MB/s\n", bytes / t_write);
  }
}
