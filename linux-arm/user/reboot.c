// 再起動する。bootsel という名前で動かすと、USB で書き込むモードに入る
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv) {
  int n = strlen(argv[0]), boot = n >= 7 && !strcmp(argv[0] + n - 7, "bootsel");
  sync();
  syscall(SYS_reboot, 0xfee1dead, 672274793, boot ? 0xa1b2c3d4 : 0x01234567, "bootsel");
  return 1;                                    // ここに戻るのは、失敗したときだけ
}
