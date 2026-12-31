// 最初のプログラム。端末でシェルを起動し、終わったらまた起動する。
// BusyBox の init でも動くが、その分 RAM を多く使うので、要ることだけを書いた
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

#define USB_TTY "/tmp/.ttyGS0"
static const char hello[] = "\r\nLinux on RP2350 (Arm Cortex-M33)\r\n\r\n";
static char *const sh[] = {"-sh", 0}, *const env[] = {"HOME=/tmp", "PATH=/bin:/sbin:/usr/bin:/usr/sbin", "TERM=vt100", "PS1=# ", 0};

static int start(const char *tty) {               // tty でシェルを起動する
  int p = vfork();
  if (p) return p;
  setsid();                                    // 端末の持ち主になる。Ctrl-C が効くのは、このため
  int f = open(tty, O_RDWR);
  if (f < 0) _exit(1);
  ioctl(f, TIOCSCTTY, 1); dup2(f, 0); dup2(f, 1); dup2(f, 2); if (f > 2) close(f);
  write(1, hello, sizeof hello - 1); chdir("/tmp");
  execve("/bin/sh", sh, env); _exit(127);
}

// USB の端末 (/dev/ttyGS0)。番号は Linux が決めるので、読んで /tmp に作る。Pico 2 にはないので 0 を返す
static int usb_tty(void) {
  char b[16]; int f = open("/sys/class/tty/ttyGS0/dev", O_RDONLY), n = f < 0 ? 0 : read(f, b, sizeof b), v[2] = {0, 0}, k = 0;
  if (f >= 0) close(f);
  for (int i = 0; i < n; i++) if (b[i] == ':') k = 1; else if (b[i] >= '0') v[k] = v[k] * 10 + b[i] - '0';
  return v[0] && !mknod(USB_TTY, S_IFCHR | 0600, makedev(v[0], v[1]));
}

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
  static char *const rc[] = {"rc", 0};
  if (big && !vfork()) { execve("/etc/rc", rc, env); _exit(1); }      // USB の LAN とページ
  int usb = usb_tty(), p = start("/dev/ttyAMA0"), u = usb ? start(USB_TTY) : -1;
  for (;;) {
    int d = wait(0);                           // 親のいなくなったプログラムも、ここで片付ける
    if (d == p) p = start("/dev/ttyAMA0");
    if (d == u) { usleep(200000); u = start(USB_TTY); }      // ケーブルを抜いて挿し直すと、シェルは終わる。新しく起動する
  }
}
