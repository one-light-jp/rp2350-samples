// コア 1 の本体。仕事ごとに、FreeRTOS のタスクを 1 つ作る
//   echo fill 0 0 255 > /dev/core1           カラー LED (led.c)
//   echo tasks > /dev/core1; cat /dev/core1  動いているタスクの一覧
//
// 自分の仕事を追加するには: タスクの関数を書き、app_main に c1_task を 1 行追加する
#include <string.h>
#include "core1.h"

void led_init(void);
void led_command(const char *line);

// 幅をそろえて文字を追加する。w が負なら左にそろえる
static char *text(char *p, const char *s, int w) {
  int n = strlen(s);
  for (int i = n; i < w; i++) *p++ = ' ';
  while (*s) *p++ = *s++;
  for (int i = n; i < -w; i++) *p++ = ' ';
  *p = 0;
  return p;
}

static char *number(char *p, uint32_t v, int w) {
  char d[11], *q = d + 10;
  *q = 0;
  do *--q = '0' + v % 10; while (v /= 10);
  return text(p, q, w);
}

static void tasks(void) {
  static TaskStatus_t t[16]; static char s[96]; uint64_t total;
  int n = uxTaskGetSystemState(t, 16, &total);
  c1_print("名前        優先度  時間  スタックの残り\n");
  for (int i = 0; i < n; i++) {
    char *p = text(s, t[i].pcTaskName, -12);
    p = number(p, t[i].uxCurrentPriority, 6);
    p = text(number(p, total ? t[i].ulRunTimeCounter * 100 / total : 0, 5), "%", 0);
    text(number(p, t[i].usStackHighWaterMark * 4, 7), " バイト\n", 0);
    c1_print(s);
  }
  text(number(text(s, "空きメモリー ", 0), xPortGetFreeHeapSize(), 0), " バイト\n", 0);
  c1_print(s);
}

// Linux から届いた命令を、係のタスクへ渡す
static void console(void *arg) {
  static char line[C1_LINE];
  while (true) {
    c1_getline(line, sizeof line);
    if (!strcmp(line, "tasks")) tasks();
    else led_command(line);
  }
}

void app_main(void) {
  c1_task("console", console, 2048, 2);
  led_init();
}
