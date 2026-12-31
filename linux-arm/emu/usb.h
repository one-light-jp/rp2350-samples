// RP2350 の USB の回路と、つないだ PC の模擬。PC 役は、番地を決め、設定を読み、シリアルの端末 (CDC ACM) と LAN (CDC NCM) としてやり取りする
//   環境変数 USBIN=ファイル: PC から送る文字 (0x01 は 0.5 秒待つ印、0x02 はケーブルの挿し直し)。USBOUT=ファイル: 届いた文字。USBLOG=1: やり取りの記録
//   TAP=t0: LAN の先を、この PC の Linux の通信機能につなぐ (名前は自由)。sudo なしなら、unshare -Urn の中で動かす
#include <fcntl.h>
#include <linux/if.h>
#include <linux/if_tun.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
static u8 udp[4096], ulog; static u32 ur[0x120 / 4]; static u64 usbt = 1; static ucontext_t umain, upc; static u8 ustack[256 << 10];
static u8 *usbin; static FILE *usbout; static int uaddr, utog[32], uwait; static u32 upk, unak, uin, uout, uenum; static u64 ufirst, ulast;
#define UR(a) ur[(a) >> 2]
#define DPW(a) (*(u32 *)(udp + (a)))
static u32 usbints(void) { u32 s = UR(0x50); return (UR(0x58) ? 16 : 0) | (s >> 19 & 1) << 12 | (s >> 17 & 1) << 16 | (s >> 4 & 1) << 14 | (s >> 11 & 1) << 15; }
static u32 usbrd(u32 a) {                              // 0x50110000 からのレジスター
  a &= 0xfff; return a == 0x98 ? usbints() & UR(0x90) : a == 0x8c ? usbints() : a < 0x120 ? UR(a) : 0;
}
static void usbwr(u32 a, u32 v) {
  int k = a >> 12 & 3; a &= 0xfff; if (a >= 0x120) return;
  if (a == 0x50 || a == 0x58 || a == 0x64) { if (k == 0 || k == 3) UR(a) &= ~v; return; }          // 1 を書くと消える
  u32 o = UR(a); UR(a) = k == 1 ? o ^ v : k == 2 ? o | v : k == 3 ? o & ~v : v;
  if (a == 0x60) UR(0x64) |= UR(0x60);                 // 取り戻す
}
static void uw(double t) { usbt += (u64)(t * MHZ); swapcontext(&upc, &umain); }                     // PC 役が t us 待つ
static int ualive(void) { return (UR(0x4c) >> 16 & 1) && (UR(0x40) & 7) == 1 && (UR(0x74) & 9) == 9 && (UR(0x78) & 12) == 12; }
enum { NAK = -1, STALLED = -2, SILENT = -3 };
static int uready(int i, int addr) {                   // 相手がいるか、用意ができているか
  uw(20); upk++;
  if (!ualive() || UR(0) != (u32)addr) return SILENT;
  if (i > 1 && !(DPW(i * 4) >> 31)) return SILENT;
  u32 b = DPW(0x80 + i * 4);
  if (b >> 11 & 1 && (i > 1 || UR(0x68) >> i & 1)) return STALLED;
  if (!(b >> 10 & 1) || (!(i & 1) && !(b >> 15 & 1))) { unak++; return NAK; }
  if ((b >> 13 & 1) != (u32)utog[i]) die("USB の DATA0/1 が合わない。番号*2+OUT", i);
  return 0;
}
static void udone(int i, u32 b) { DPW(0x80 + i * 4) = b & ~(1u << 10); UR(0x58) |= 1u << i; utog[i] ^= 1; }
static int utin(int i, int addr, u8 *d) {
  int e = uready(i, addr); if (e) return e;
  u32 b = DPW(0x80 + i * 4), n = b & 0x3ff, at = i ? DPW(i * 4) & 0xffff : 0x100; if (n > 64) die("USB の長さ", n);
  memcpy(d, udp + at, n); uw(n * 0.75); udone(i, b & ~(1u << 15)); return n;
}
static int utout(int i, int addr, const u8 *d, int n) {
  int e = uready(i, addr); if (e) return e;
  u32 b = DPW(0x80 + i * 4), at = i > 1 ? DPW(i * 4) & 0xffff : 0x100; if ((int)(b & 0x3ff) < n) die("USB の置き場より長い", b);
  memcpy(udp + at, d, n); uw(n * 0.75); udone(i, (b & ~0x3ffu) | 1u << 15 | n); return n;
}
#define TRY(x) ({ int e_, t_ = 0; while ((e_ = (x)) == NAK && ++t_ < 100000) uw(30); if (e_ == NAK) die("USB が答えない", t_); e_; })
static int usetup(int addr, u32 a, u32 b) {            // 設定の始まり。いつも受け取られる
  uw(30); if (!ualive() || UR(0) != (u32)addr) return SILENT;
  DPW(0) = a; DPW(4) = b; UR(0x50) |= 1u << 17; UR(0x68) = 0; utog[0] = utog[1] = 1; uw(5); return 0;
}
static int uctl(int addr, int type, int req, int val, int idx, int len, u8 *d) {
  int e = usetup(addr, type | req << 8 | val << 16, idx | len << 16), n = 0; if (e) return e;
  if (len && type >> 7) { do { e = TRY(utin(0, addr, d + n)); if (e < 0) goto out; n += e; } while (n < len && e == 64); utog[1] = 1; e = TRY(utout(1, addr, d, 0)); }
  else { for (; n < len; n += e) if ((e = TRY(utout(1, addr, d + n, len - n > 64 ? 64 : len - n))) < 0) goto out; utog[0] = 1; u8 x[64]; e = TRY(utin(0, addr, x)); }
out:
  if (ulog) { fprintf(stderr, "[USB %.3f 秒] %02x %02x %04x %04x %d →", cyc / (MHZ * 1e6), type, req, val, idx, len); if (e < 0) fprintf(stderr, " %s", e == STALLED ? "STALL" : "返事なし"); else for (int i = 0; i < n; i++) fprintf(stderr, " %02x", d[i]); fputc('\n', stderr); }
  return e < 0 ? e : n;
}
static void need(int ok, const char *m) { if (!ok) die(m, UR(0)); }
static int tap = -1; static u32 lanin, lanout, pcms;   // LAN: 届いたフレーム、送ったフレーム
static void tapopen(const u8 *name) {                  // name: ボードが決めた、PC 側の番号 (16 進の UTF-16)
  struct ifreq q = {0}; if (!getenv("TAP")) return;
  if (tap < 0) { strncpy(q.ifr_name, getenv("TAP"), 15); q.ifr_flags = IFF_TAP | IFF_NO_PI; tap = open("/dev/net/tun", O_RDWR | O_NONBLOCK); if (tap < 0 || ioctl(tap, TUNSETIFF, &q)) { perror("TAP"); exit(1); } }
  strncpy(q.ifr_name, getenv("TAP"), 15); int so = socket(AF_INET, SOCK_DGRAM, 0); char t[13] = {0}; for (int i = 0; i < 12; i++) t[i] = name[2 + i * 2];
  q.ifr_hwaddr.sa_family = 1; for (int i = 0; i < 6; i++) { unsigned x; sscanf(t + i * 2, "%2x", &x); q.ifr_hwaddr.sa_data[i] = x; }
  if (ioctl(so, SIOCSIFHWADDR, &q)) perror("TAP の番号"); ioctl(so, SIOCGIFFLAGS, &q); q.ifr_flags |= IFF_UP; ioctl(so, SIOCSIFFLAGS, &q); close(so);
}
static void pace(void) {                               // 本物の通信機能とつなぐときは、模擬の時計を本物より先へ進めない
  static double t0; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); double now = t.tv_sec + t.tv_nsec * 1e-9, sim = cyc / (MHZ * 1e6);
  if (t0 == 0) t0 = now - sim; if (sim > now - t0) usleep((sim - (now - t0)) * 1e6);
}
static void ncmrx(const u8 *b, int n) {                // 1 つにまとまって届いたフレームを分ける
#define L16(p) ((p)[0] | (p)[1] << 8)
  if (n < 28 || memcmp(b, "NCMH", 4) || L16(b + 4) != 12 || L16(b + 8) != n) die("NCM の見出しがおかしい", n);
  int at = L16(b + 10); if (at + 16 > n || memcmp(b + at, "NCM0", 4)) die("NCM の一覧がおかしい", at);
  for (const u8 *e = b + at + 8; L16(e + 2); e += 4) { int o = L16(e), l = L16(e + 2); if (o + l > n) die("NCM の長さがおかしい", l); lanin++; if (tap >= 0 && write(tap, b + o, l) < 0) perror("TAP へ"); }
}
static void upcrun(void) {
  static u8 d[1024], rb[16384], tb[2048]; int in, out, ni, lc_, ld, lin, lout, rn, tn, tp;
again:
  while (!ualive()) uw(1000);
  if (!(APB(0x40010060) >> 11 & 1) || APB(0x40010060) >> 5 & 7) die("USB の時計 (clk_usb) が、PLL_USB で動いていない", APB(0x40010060));
  uw(100000);                                          // 挿してから 0.1 秒待つ
  for (int t = 0;; t++) {                              // 消去で 0.15 秒止まっていることがあるので、PC と同じようにやり直す
    UR(0x50) |= 1u << 19; uaddr = 0; uw(50000);
    if (uctl(0, 0x80, 6, 0x100, 0, 64, d) == 18) break;
    if (t > 5) die("最初の設定が読めない", t); }
  UR(0x50) |= 1u << 19; uw(50000);
  usetup(0, 0x01000680, 18 << 16); uw(200);            // 途中でやめて、次の設定を始めても、混ざらないこと
  need(uctl(0, 0, 5, 7, 0, 0, d) == 0, "番地が決まらない"); uw(2000); uaddr = 7;
  need(uctl(7, 0x80, 6, 0x100, 0, 18, d) == 18 && d[1] == 1, "装置の説明が読めない"); int ser = d[16];
  need(uctl(7, 0x80, 6, 0x600, 0, 10, d) == STALLED, "ない物 (高速の説明) を断らない");
  for (int i = 1; i <= 3; i++) if (d[13 + i] || 1) { int n = uctl(7, 0x80, 6, 0x300 | i, 0x409, 255, d); if (ulog && n > 0) { fprintf(stderr, "[USB] 名前 %d: ", i); for (int k = 2; k < n; k += 2) fputc(d[k], stderr); fputc('\n', stderr); } } (void)ser;
  need(uctl(7, 0x80, 6, 0x200, 0, 9, d) == 9, "設定の説明が読めない"); int total = d[2] | d[3] << 8, conf = d[5];
  need(uctl(7, 0x80, 6, 0x200, 0, 255, d) == total, "設定の説明の長さが合わない");
  in = out = ni = lc_ = ld = lin = lout = rn = tn = tp = 0; int cls = 0, itf = 0, mac = 0;
  for (int i = 0; i < total; i += d[i]) {
    u8 *p = d + i;
    if (p[1] == 4) { itf = p[2]; cls = p[5] << 8 | (p[5] == 10 ? p[7] : p[6]); if (cls == 0x20d) lc_ = itf; if (cls == 0xa01) ld = itf; }
    if (p[1] == 0x24 && p[2] == 15) mac = p[3];
    if (p[1] == 5) { int e = p[2] & 15, isin = p[2] >> 7; if (cls == 0x202) ni = e; else if (cls == 0x20d) ; else if (cls == 0xa01) *(isin ? &lin : &lout) = e; else *(isin ? &in : &out) = e; }
  }
  need(in && out && ni, "シリアルの端末の形をしていない");
  if (lin) { need(uctl(7, 0x80, 6, 0x3ee, 0, 18, d) == 18 && !memcmp(d + 2, "M\0S\0F\0T\0001\0000\0000", 14), "Windows 向けの印がない"); int v = d[16]; need(uctl(7, 0xc0, v, 0, 4, 255, d) >= 40 && !memcmp(d + 18, "WINNCM", 6), "WINNCM と答えない");
    need(uctl(7, 0x80, 6, 0x300 | mac, 0x409, 255, d) == 26, "LAN の番号が読めない"); tapopen(d); }
  need(uctl(7, 0, 9, conf, 0, 0, d) == 0, "設定を選べない"); memset(utog, 0, sizeof utog);
  need(uctl(7, 0x80, 0, 0, 0, 2, d) == 2, "状態が読めない");
  need(uctl(7, 2, 3, 0, in | 0x80, 0, d) == 0 && uctl(7, 0x82, 0, 0, in | 0x80, 2, d) == 2 && d[0] == 1, "止められない");
  need(utin(in * 2, 7, d) == STALLED, "止めたのに STALL を返さない");
  need(uctl(7, 2, 1, 0, in | 0x80, 0, d) == 0 && uctl(7, 0x82, 0, 0, in | 0x80, 2, d) == 2 && !d[0], "元に戻せない"); utog[in * 2] = 0;
  u8 lc[7] = {0x00, 0xc2, 1, 0, 0, 0, 8}; need(uctl(7, 0x21, 0x20, 0, 0, 7, lc) == 7, "速さを送れない");
  need(uctl(7, 0xa1, 0x21, 0, 0, 7, d) == 7 && !memcmp(d, lc, 7), "速さが合わない");
  if (lin) {
    need(uctl(7, 0xa1, 0x80, 0, lc_, 28, d) == 28 && L16(d) == 28, "NCM の大きさが読めない"); u8 sz[4] = {0, 0x40, 0, 0}; need(uctl(7, 0x21, 0x86, 0, lc_, 4, sz) == 4, "NCM の大きさを決められない");
    need(uctl(7, 0x21, 0x43, 0xe, lc_, 0, d) == 0, "LAN の受け方を決められない"); need(uctl(7, 1, 11, 1, ld, 0, d) == 0, "LAN を始められない"); utog[lin * 2] = utog[lout * 2 + 1] = 0; }
  uw(300000); need(uctl(7, 0x21, 0x22, 3, 0, 0, d) == 0, "端末を開けない"); uenum++;                // 端末のソフトを開く
  u64 resume = usbt + MHZ * 500000ull;
  for (;;) {
    int e = utin(in * 2, 7, d), idle = e <= 0;
    if (e > 0) { if (!ufirst) ufirst = usbt; ulast = usbt; uin += e; if (usbout) fwrite(d, 1, e, usbout), fflush(usbout); }
    if (e == SILENT || e == STALLED) die("端末の受け取りで返事がない", e);
    e = utin(ni * 2, 7, d + 64); if (e == SILENT || e == STALLED) die("知らせの返事がない", e);
    if (usbin && *usbin && usbt > resume) {
      if (*usbin == 1) { usbin++; resume = usbt + MHZ * 500000ull; }
      else if (*usbin == 2) { usbin++; UR(0x50) |= 1u << 4; uw(300000); UR(0x50) |= 1u << 11; goto again; }  // 抜いて、挿し直す
      else { int n = 0; while (n < 64 && usbin[n] > 2) n++; e = utout(out * 2 + 1, 7, usbin, n); if (e > 0) usbin += e, uout += e, idle = 0; else if (e != NAK) die("端末の送信で返事がない", e); }
    }
    if (lin) {
      e = utin(lin * 2, 7, rb + rn); if (e == SILENT || e == STALLED) die("LAN の受け取りで返事がない", e);
      if (e >= 0) { rn += e; idle = 0; if (e < 64 || rn == sizeof rb) { if (rn) ncmrx(rb, rn); rn = 0; } else if (rn + 64 > (int)sizeof rb) die("NCM が長すぎる", rn); }
      if (!tn && tap >= 0) { int n = read(tap, tb + 28, 1600); if (n > 0) { memset(tb, 0, 28); memcpy(tb, "NCMH\x0c", 5); memcpy(tb + 12, "NCM0\x10", 5); tb[10] = 12; tb[20] = 28; tb[22] = n; tb[23] = n >> 8; tn = 28 + n; tb[8] = tn; tb[9] = tn >> 8; tp = 0; lanout++; } }
      if (tn) { int n = tn - tp > 64 ? 64 : tn - tp; e = utout(lout * 2 + 1, 7, tb + tp, n); if (e == SILENT || e == STALLED) die("LAN の送信で返事がない", e); if (e >= 0) { idle = 0; tp += n; if (n < 64) tn = 0; } }
    }
    if (tap >= 0 && usbt / MHZ / 1000 != pcms) pcms = usbt / MHZ / 1000, pace();
    if (idle) uw(100);
  }
}
static void usbrun(void) {                             // PC 役を、今の時刻まで進める
  if (usbt == 1) {
    char *f = getenv("USBIN"); FILE *g; static u8 buf[1 << 20]; if (f && (g = fopen(f, "rb"))) buf[fread(buf, 1, sizeof buf - 1, g)] = 0, usbin = buf, fclose(g);
    if ((f = getenv("USBOUT"))) usbout = fopen(f, "wb"); ulog = !!getenv("USBLOG");
    UR(0x40) = 4; UR(0x74) = 1; getcontext(&upc); upc.uc_stack.ss_sp = ustack; upc.uc_stack.ss_size = sizeof ustack; upc.uc_link = 0; makecontext(&upc, upcrun, 0); usbt = 2;
  }
  while (usbt <= cyc) swapcontext(&umain, &upc);
}
