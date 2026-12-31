// 最初のプログラム。端末でシェルを起動し、終わったらまた起動する。
// BusyBox の init でも動くが、その分 RAM を多く使うので、要ることだけを書いた
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <unistd.h>

static const char hello[] = "\r\nLinux on RP2350 (Arm Cortex-M33)\r\n\r\n";
static char *const sh[] = {"-sh", 0}, *const env[] = {"HOME=/tmp", "PATH=/bin:/sbin:/usr/bin:/usr/sbin", "TERM=vt100", "PS1=# ", 0};

int main(void) {
  mount("proc", "/proc", "proc", 0, 0);
  mount("sysfs", "/sys", "sysfs", 0, 0);        // Pico 2 のカーネルにはないので、失敗してよい
  struct sysinfo s; sysinfo(&s);
  int big = s.totalram * s.mem_unit > 1 << 20;  // RP2350Bボード (PSRAM あり)
  mount("ramfs", "/tmp", "ramfs", 0, 0);
  // /tmp は RAM の上にある。大きいファイルで RAM を使い切ると rm も動かなくなるので、1 つ 16 KB (PSRAM があれば 1 MB。ulimit -f で変えられる) までにする
  struct rlimit lim; lim.rlim_cur = big ? 1 << 20 : 16384; lim.rlim_max = big ? RLIM_INFINITY : 16384; setrlimit(RLIMIT_FSIZE, &lim);
  mount("mtd:data", "/data", "jffs2", MS_NOATIME, 0);   // フラッシュのディスク。Pico 2 にはないので、失敗してよい
  usleep(300000);                              // 起動の文字が出終わるのを待つ
  for (;;) {
    int p = vfork();
    if (!p) {
      setsid();                                // 端末の持ち主になる。Ctrl-C が効くのは、このため
      int f = open("/dev/ttyAMA0", O_RDWR);
      ioctl(f, TIOCSCTTY, 1); dup2(f, 0); dup2(f, 1); dup2(f, 2); if (f > 2) close(f);
      write(1, hello, sizeof hello - 1); chdir("/tmp");
      execve("/bin/sh", sh, env); _exit(127);
    }
    while (wait(0) != p) ;                     // 親のいなくなったプログラムも、ここで片付ける
  }
}
