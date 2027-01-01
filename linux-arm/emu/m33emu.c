// Pico 2 と RP2350Bボード (RP2350、Arm) の模擬実行。起動プログラムと Linux の確認に使う分だけを作ってある
//   gcc -O2 -o m33emu m33emu.c && ./m33emu flash.bin [秒] [PC へ送る文字のファイル]
// 1 命令 = 1 サイクル (150 MHz) として数える。速さの測定には使えない。コア 1 は、Linux が起こしたときだけ動く
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32; typedef uint16_t u16; typedef uint8_t u8;
#define FLASH_SZ (16u << 20)
#define PSRAM_SZ (8u << 20)      // GP47 を XIP_CS1 にして、ID を読み、4 ビットの動作に切り替えるまで使えない
#define SRAM_SZ (520u << 10)
#define MHZ 150
static u8 *flash, *psram, *sram, rom[32 << 10];
static u32 r[16], sp_[2], splim[2], primask, basepri, faultmask, control, N, Z, C, V, itstate, ipsr;   // sp_[0]=MSP, [1]=PSP
static u32 apb[0x140000 / 4], vtor, shcsr, shpr[3], cpacr, ccr = 0x201, actlr, cfsr, bfar, fpccr = 0xc0000000u;
static u32 en[2], pend[2], act[2], syspend, sysact; static u8 prio[64];
static u32 syst_csr, syst_rvr, syst_cvr; static u64 cyc, syst_next; static u32 ipc; static int excl, sleeping;
static u32 alarm_[4], armed, tintr, tinte; static const char *in; static u32 rxd, rxfull; static u64 rxnext;
static u32 hist[64], hp; static int trace_faults;
#define APB(a) apb[((a) - 0x40000000u) >> 2]
static u32 gpio_out, gpio_oe, blink[2]; static int psram_id, psram_on, qcmd, qn, qh, qt; static u8 qrx[64];
static u32 last2; static u64 lastout, w2;
static int noxip, flushed; static u32 nerase, nprog;      // フラッシュの書き込み中で、読めない。消去した 64 KB の数、書いたページの数
static void dump(void) {
  fprintf(stderr, "\nirq en=%08x/%08x pend=%08x/%08x act=%08x/%08x prio0=%02x sysact=%08x shpr=%08x,%08x,%08x basepri=%02x 時計 armed=%x alarm=%u intr=%x inte=%x", en[0], en[1], pend[0], pend[1], act[0], act[1], prio[0], sysact, shpr[0], shpr[1], shpr[2], basepri, armed, alarm_[0], tintr, tinte);
  fprintf(stderr, "\npc=%08x ipsr=%u control=%u primask=%u it=%02x cfsr=%08x bfar=%08x\n", ipc, ipsr, control, primask, itstate, cfsr, bfar);
  for (int i = 0; i < 16; i++) fprintf(stderr, "r%-2d=%08x%c", i, r[i], i % 4 == 3 ? '\n' : ' ');
  fprintf(stderr, "msp=%08x psp=%08x 直前:", sp_[0], sp_[1]); for (int i = 12; i; i--) fprintf(stderr, " %08x", hist[(hp - i) & 63]); fputc('\n', stderr);
}
static void die(const char *m, u32 v) { fflush(stdout); fprintf(stderr, "\n[emu] 止まりました: %s %08x (%.3f 秒)", m, v, cyc / (MHZ * 1e6)); dump(); exit(1); }
// ---- 2 つのコア。下の変数はいつも「今のコア」の物で、切り替えるときに入れ替える
#define CORE(X) X(r) X(sp_) X(splim) X(primask) X(basepri) X(faultmask) X(control) X(N) X(Z) X(C) X(V) X(itstate) X(ipsr) X(vtor) X(shcsr) X(shpr) X(cpacr) X(ccr) X(actlr) X(cfsr) X(bfar) X(fpccr) \
  X(en) X(pend) X(act) X(syspend) X(sysact) X(prio) X(syst_csr) X(syst_rvr) X(syst_cvr) X(syst_next) X(ipc) X(npc) X(fault_ex) X(excl) X(sleeping)
static u32 npc, fault_ex;                              // 次の命令の番地。命令の途中で起きた例外の番号
#define FIELD(v) __typeof__(v) v;
static struct { CORE(FIELD) } other;                   // 止まっている方のコア
static int cur, c1on, c1boot, c1seq; static u32 c1cmd[6], fifo[2][8], nfifo[2], bell[2]; static u64 c1cyc;
static u32 alarm1[4], armed1, tintr1, tinte1;           // TIMER1 は、コア 1 が使う
static int c1rv; static void rvinit(u32, u32, u32);
static int smp, gpiolog, fwof[2], froe[2]; static u32 spin, nwof;   // SMP=1: 2 つのコアで 1 つの OS を動かす。コア 1 も、フラッシュと TIMER0 を使う。スピンロックと FIFO も本物に合わせる
static void swapcore(void) {
#define SWAP(v) { __typeof__(v) t_; memcpy(&t_, &v, sizeof v); memcpy(&v, &other.v, sizeof v); memcpy(&other.v, &t_, sizeof v); }
  CORE(SWAP) excl = other.excl = 0; cur ^= 1;
}
static void step(void); static void run1(void);
#include "pio.h"
static u32 dmard(u32 b); static void dmawr(u32 b, u32 v); static u32 hxr[16];
#include "usb.h"
#define SPI (control >> 1 & 1 & !ipsr)
static u64 us(void) { return cyc / MHZ; }
static u32 uart_ris(void) { return APB(0x4007003c); }

static u32 *memp(u32 a, int n, int wr) {
  if (a - 0x20000000u <= SRAM_SZ - n) return (u32 *)(sram + (a - 0x20000000u));
  if (cur && !smp && (a & ~0x04000000u) - 0x10000000u < 0x2000000u) die("コア 1 が、フラッシュか PSRAM を使った", a);
  if (noxip && (a & ~0x04000000u) - 0x10000000u < 0x2000000u) die("フラッシュの書き込み中に、フラッシュか PSRAM を使った", a);
  if ((a & ~0x04000000u) - 0x10000000u <= FLASH_SZ - n && !wr) return (u32 *)(flash + (a & (FLASH_SZ - 1)));
  if (psram_on && (a & ~0x04000000u) - 0x11000000u <= PSRAM_SZ - n && (!wr || APB(0x400c8000) >> 11 & 1)) return (u32 *)(psram + (a & (PSRAM_SZ - 1)));   // 0x15000000 からは、キャッシュなしの番地
  if (a <= sizeof rom - n && !wr) return (u32 *)(rom + a);
  return 0;
}
static u32 io_rd(u32 a) {
  u32 b = a & ~3u;
  if (b >= 0xe0000000u) switch (b) {
    case 0xe000e004: return 1;                         // ICTR: 33〜64 本
    case 0xe000e008: return actlr;
    case 0xe000e010: { u32 v = syst_csr; syst_csr &= ~0x10000u; return v; }
    case 0xe000e014: return syst_rvr;  case 0xe000e018: return syst_csr & 1 ? (syst_next - cyc) & 0xffffff : syst_cvr;
    case 0xe000e100: case 0xe000e180: return en[0];  case 0xe000e104: case 0xe000e184: return en[1];
    case 0xe000e200: case 0xe000e280: return pend[0];  case 0xe000e204: case 0xe000e284: return pend[1];
    case 0xe000e300: return act[0];  case 0xe000e304: return act[1];
    case 0xe000ed00: return 0x411fd210;
    case 0xe000ed04: return ipsr | (syspend >> 14 & 1) << 28 | (syspend >> 15 & 1) << 26 | (__builtin_popcount(sysact) + __builtin_popcount(act[0]) + __builtin_popcount(act[1]) <= 1) << 11;   // RETTOBASE
    case 0xe000ed08: return vtor;  case 0xe000ed0c: return 0xfa050000;  case 0xe000ed10: return 0;
    case 0xe000ed14: return ccr;  case 0xe000ed18: return shpr[0];  case 0xe000ed1c: return shpr[1];  case 0xe000ed20: return shpr[2];
    case 0xe000ed24: return shcsr;  case 0xe000ed28: return cfsr;  case 0xe000ed38: return bfar;  case 0xe000ed88: return cpacr;
    case 0xe000ed40: return 0x30;  case 0xe000ed44: return 0x210;  case 0xe000ed50: return 0x00101f40;
    case 0xe000ed78: return 0x09000003;  case 0xe000ed7c: return 0;  case 0xe000ed90: return 8 << 8;  case 0xe000ef34: return fpccr;
    default: if (b - 0xe000e400u < 64) { u32 v; memcpy(&v, prio + (b - 0xe000e400u), 4); return v; } return 0;
  }
  if (b == 0xd0000000) return cur;
  if (b == 0xd0000050) return smp ? froe[cur] << 3 | fwof[cur] << 2 | (nfifo[!cur] < 4) << 1 | !!nfifo[cur] : 2 | !!nfifo[cur];
  if (smp && b == 0xd000005c) return spin;
  if (smp && b - 0xd0000100u < 128) { u32 m = 1u << (b >> 2 & 31); if (spin & m) return 0; spin |= m; return m; }
  if (smp && b == 0xd0000058 && !nfifo[cur]) froe[cur] = 1;
  if (b == 0xd0000058) { u32 v = fifo[cur][0]; if (nfifo[cur]) memmove(fifo[cur], fifo[cur] + 1, 28), nfifo[cur]--; return v; }
  if (b == 0xd0000180 || b == 0xd0000184) return bell[!cur];
  if (b == 0xd0000188 || b == 0xd000018c) return bell[cur];
  if (b >= 0x50200000u && b < 0x50500000u) return piord(b);
  if ((b & ~0xfffu) == 0x400b8000u) switch (b & 0xfff) { case 0x28: case 0xc: return us(); case 0x24: case 8: return us() >> 32; case 0x20: return armed1; case 0x3c: return tintr1; case 0x40: return tinte1; case 0x44: return tintr1 & tinte1; default: return (b & 0xfff) - 0x10 < 16 ? alarm1[(b >> 2) & 3] : 0; }
  if (b == 0xd0000004) { static int b_ = -1; if (b_ < 0) b_ = !!getenv("BTN"); return gpio_out | (b_ && us() % 1000000 < 100000 ? 0 : 1u << 16); }   // ボタン (GP16)。BTN=1 なら、1 秒に 1 回、0.1 秒押す
  if (b == 0xd0000010) return gpio_out;
  if (b == 0xd0000030) return gpio_oe;
  if (b >= 0xd0000000u && b < 0xd0040000u) return b == 0xd0000050 ? 2 : b - 0xd0000100u < 128 ? 1 : 0;   // FIFO は書ける、スピンロックは取れる
  if (b >= 0x50100000u && b < 0x50101000u) return DPW(b & 0xfff);
  if (b >= 0x50110000u && b < 0x50114000u) return usbrd(b);
  if (b >= 0x50000000u && b < 0x50001000u) return dmard(b);
  if (b >= 0x50000000u && b < 0x50800000u) return 0;
  if (b < 0x40000000u || b >= 0x40140000u) { bfar = a; cfsr |= 0x8200; fault_ex = 5; return 0; }
  b &= ~0x3000u;
  switch (b) {
    case 0x40020008: return ~APB(0x40020000);                                                    // RESET_DONE
    case 0x40048004: return APB(0x40048000) >> 12 == 0xfab ? 0x80001000 : 0;                      // XOSC
    case 0x40050000: case 0x40058000: return APB(b) | ((APB(b + 4) & 0x21) ? 0 : 1u << 31);       // PLL LOCK
    case 0x40010038: return 1u << (APB(0x40010030) & 3);  case 0x40010044: return 1u << (APB(0x4001003c) & 1);  // CLK_REF/SYS_SELECTED
    case 0x40070000: { rxfull = 0; APB(0x4007003c) &= ~0x50u; return rxd; }
    case 0x40070018: return 0x80 | (rxfull ? 0 : 0x10);
    case 0x400d0000: return (APB(b) & ~2u) | 1 << 11 | (qh == qt) << 16;
    case 0x400f0114: case 0x400f0118: case 0x400f011c: case 0x400f0120: case 0x400f0124: case 0x400f0128: return rand() ^ rand() << 16;   // 乱数の回路
    case 0x400d0008: return qh != qt ? qrx[qt++ & 63] : 0;
    case 0x40070040: return uart_ris() & APB(0x40070038);
    case 0x400b0024: case 0x400b0008: return us() >> 32;  case 0x400b0028: case 0x400b000c: return us();
    case 0x400b0020: return armed;  case 0x400b003c: return tintr;  case 0x400b0040: return tinte;  case 0x400b0048: return tintr & tinte;
  }
  if (b >= 0x400e080cu && b < 0x400e082cu) return 1;   // ブート RAM のロックは、いつも取れる
  if (b >= 0x40108000u && b < 0x40108048u && (b - 0x40108000u) % 12 == 0) return APB(b) | (APB(b) & 1) << 1;   // TICKS が動作中
  return APB(b);
}
static void io_wr(u32 a, u32 v, int n) {
  u32 b = a & ~3u;
  if (b >= 0xe0000000u) {
    if (b - 0xe000e400u < 64) { memcpy(prio + (a - 0xe000e400u), &v, n); return; }
    if (n == 1 && b - 0xe000ed18u < 12) { ((u8 *)shpr)[a - 0xe000ed18u] = v; return; }
    switch (b) {
      case 0xe000e008: actlr = v; return;
      case 0xe000e010: if (v & ~syst_csr & 1) syst_next = cyc + syst_rvr + 1; syst_csr = v & 7; return;  case 0xe000e014: syst_rvr = v & 0xffffff; return;  case 0xe000e018: syst_cvr = 0; syst_next = cyc + syst_rvr + 1; return;
      case 0xe000e100: en[0] |= v; return;  case 0xe000e104: en[1] |= v; return;  case 0xe000e180: en[0] &= ~v; return;  case 0xe000e184: en[1] &= ~v; return;
      case 0xe000e200: pend[0] |= v; return;  case 0xe000e204: pend[1] |= v; return;  case 0xe000e280: pend[0] &= ~v; return;  case 0xe000e284: pend[1] &= ~v; return;
      case 0xe000ed04: if (v >> 28 & 1) syspend |= 1 << 14; if (v >> 27 & 1) syspend &= ~(1u << 14); if (v >> 26 & 1) syspend |= 1 << 15; if (v >> 25 & 1) syspend &= ~(1u << 15); return;
      case 0xe000ed08: if (v & 127) die("VTOR のそろえ方", v); vtor = v; return;
      case 0xe000ed0c: if (v >> 16 == 0x5fa && v & 4) { fflush(stdout); fprintf(stderr, "\n[emu] ソフトウェアのリセット\n"); exit(0); } return;
      case 0xe000ed14: ccr = v | 0x200; return;  case 0xe000ed18: shpr[0] = v; return;  case 0xe000ed1c: shpr[1] = v; return;  case 0xe000ed20: shpr[2] = v; return;
      case 0xe000ed24: shcsr = v; return;  case 0xe000ed28: cfsr &= ~v; return;  case 0xe000ed88: cpacr = v; return;  case 0xe000ef34: fpccr = v; return;
    }
    return;
  }
  if (b >= 0x18000000u && b < 0x1c000000u) return;     // キャッシュの掃除。まねしていないので、何もしない
  if (smp && b == 0xd0000050) { if (v & 4) fwof[cur] = 0; if (v & 8) froe[cur] = 0; return; }
  if (smp && b - 0xd0000100u < 128) { spin &= ~(1u << (b >> 2 & 31)); return; }
  if (b == 0xd0000054) { static int no1 = -1; if (no1 < 0) no1 = !!getenv("NO1"); if (no1) return;   // NO1=1: コア 1 が答えないとき
    if (!cur && c1boot) {                              // コア 1 は、ブート ROM の中で待っている。受け取った数を、そのまま返す
      c1cmd[c1seq] = v; c1seq = c1seq > 2 || v == (c1seq == 2) ? c1seq + 1 : 0; if (nfifo[0] < 8) fifo[0][nfifo[0]++] = v;
      if (c1seq == 6) { memset(&other, 0, sizeof other); other.vtor = c1cmd[3]; other.r[13] = other.sp_[0] = c1cmd[4]; other.r[15] = c1cmd[5] & ~1u; other.r[14] = ~0u; other.ccr = 0x201; other.cpacr = 3u << 14; other.actlr = 1u << 29; c1boot = 0; c1on = 1; c1cyc = cyc; if (c1rv) rvinit(c1cmd[3], c1cmd[4], c1cmd[5]); }
    } else if (smp && nfifo[!cur] >= 4) fwof[cur] = 1, nwof++; else if (nfifo[!cur] < 8) fifo[!cur][nfifo[!cur]++] = v;
    return;
  }
  if (b == 0xd0000180) { bell[!cur] |= v; return; }  if (b == 0xd0000184) { bell[!cur] &= ~v; return; }
  if (b == 0xd0000188) { bell[cur] |= v; return; }  if (b == 0xd000018c) { bell[cur] &= ~v; return; }
  if (b >= 0x50200000u && b < 0x50500000u) { piowr(b, v); return; }
  if (b >= 0xd0000000u && b < 0xd0040000u) {
    u32 o = gpio_out; switch (b) {
      case 0xd0000010: gpio_out = v; break;  case 0xd0000018: gpio_out |= v; break;  case 0xd0000020: gpio_out &= ~v; break;  case 0xd0000028: gpio_out ^= v; break;
      case 0xd0000030: gpio_oe = v; break;  case 0xd0000038: gpio_oe |= v; break;  case 0xd0000040: gpio_oe &= ~v; break;
    }
    if (gpiolog && gpio_out != o) fprintf(stderr, "[gpio] %.3f ms コア %d GPIO %08x\n", cyc / (MHZ * 1e3), cur, gpio_out);
    for (int i = 0; i < 2; i++) if ((gpio_out & ~o) >> (6 + i) & gpio_oe >> (6 + i) & 1 && (APB(0x40028004 + (6 + i) * 8) & 31) == 5) blink[i]++;
    return;
  }
  if (b >= 0x50100000u && b < 0x50101000u) { memcpy(udp + (a & 0xfff), &v, n); return; }
  if (b >= 0x50110000u && b < 0x50114000u) { usbwr(b, v); return; }
  if (b >= 0x50000000u && b < 0x50001000u) { dmawr(b, v); return; }
  if (b >= 0x50000000u && b < 0x50800000u) return;
  if (b < 0x40000000u || b >= 0x40140000u) { bfar = a; cfsr |= 0x8200; fault_ex = 5; return; }
  u32 k = b >> 12 & 3; b &= ~0x3000u;
  if (b >> 12 == 0x400e0 && n == 2) {                  // ブート RAM は、2 バイトの書き込みができる
    u16 *p = (u16 *)&APB(b) + (a >> 1 & 1); *p = k == 1 ? *p ^ v : k == 2 ? *p | v : k == 3 ? *p & ~v : v; return;
  }
  if (n == 1) v = (v & 255) * 0x01010101u; else if (n == 2) v = (v & 0xffff) * 0x10001u;           // 狭い書き込みは、全部の位置に写る
  if (b != 0x40070000 && k) { u32 o = (b & ~0xffu) == 0x400b0000u ? io_rd(b) : APB(b); v = k == 1 ? o ^ v : k == 2 ? o | v : o & ~v; }
  switch (b) {
    case 0x400c0000: case 0x400c0004: case 0x400c0008: case 0x400c000c: case 0x400c0010: case 0x400c0014: case 0x400c0018: case 0x400c001c: case 0x400c0020: hxr[(b & 63) / 4] = APB(b) = v; return;
    case 0x400c0024: hxr[10] = APB(b) = v; return;  case 0x400c0028: hxr[11] = APB(b) = v; return;
    case 0x40120158: APB(b) = v & 3; return;            // ARCHSEL。コアを入れ直したときに効く
    case 0x4012015c: return;
    case 0x40018004:                                   // PSM: コア 1 の電源
      if (v >> 24 & 1) c1on = c1boot = 0, nfifo[0] = nfifo[1] = 0; else if (APB(b) >> 24 & 1) APB(0x4012015c) = APB(0x40120158) & 2, c1rv = APB(0x4012015c) >> 1, c1boot = 1, c1seq = 0, fifo[0][0] = 0, nfifo[0] = 1;
      break;
    case 0x40020000: if (v >> 28 & 1) memset(ur, 0, sizeof ur), UR(0x40) = 4, UR(0x74) = 1;
      for (int i = 0; i < 3; i++) if (v >> (11 + i) & 1) piorun(cyc), memset(&pio[i], 0, sizeof pio[i]); break;
    case 0x400b8010: case 0x400b8014: case 0x400b8018: case 0x400b801c: alarm1[b >> 2 & 3] = v; armed1 |= 1u << (b >> 2 & 3); return;
    case 0x400b8020: armed1 &= ~v; return;  case 0x400b803c: tintr1 &= ~v; return;  case 0x400b8040: tinte1 = v; return;
    case 0x400e0ffc: if (!flushed) die("CS を戻す前に XIP へ戻した", b); noxip = 0; return;       // 下のブート RAM のプログラムが書く
    case 0x400d8000: if (v >> 31) { fflush(stdout); fprintf(stderr, "\n[emu] 再起動 (SCRATCH0=%08x、%.3f 秒)\n", APB(0x400d800c), cyc / (MHZ * 1e6)); exit(0); } break;
    case 0x40070000:
      if (!(APB(0x40070030) & 1)) die("UART が動いていない", b);
      if ((APB(0x40028004) & 31) != 2 || APB(0x40038004) & 0x180) die("GP0 が UART の出力になっていない", APB(0x40028004));
      putchar(v & 255); last2 = last2 << 8 | (v & 255); lastout = cyc; if ((v & 255) == '\n') fflush(stdout); APB(0x4007003c) |= 0x20; return;
    case 0x400d0000: if ((APB(b) ^ v) & 13) qn = 0, qt = qh; break;
    case 0x400d0004: {                                 // フラッシュと PSRAM へ直接送る命令
      u8 x = 0xff; int cs = (APB(0x40028004 + 47 * 8) & 31) == 9 && !(APB(0x40038004 + 47 * 4) & 0x180), q = APB(0x400d0000);
      if (q & 0xc0 && qh == qt) qn = 0;                // 自動の CS は、続けて送った分を 1 回と数える
      if (cs && q & 0x88) { if (!qn++) qcmd = v & 255; if (qcmd == 0x9f && qn == 6) x = 0x5d; if (qcmd == 0x9f && qn == 7) x = 0x46, psram_id = 1; if (qcmd == 0x35 && psram_id) psram_on = 1; }
      if (q & 0x44) { if (!qn++) qcmd = v & 255; if (qn > 1) x = qcmd == 0x35 ? 2 : qcmd == 0x05 ? 0 : 0xff; }   // フラッシュの状態: 4 ビットの動作を許可済み、書き込み中ではない
      if (!(v >> 20 & 1)) qrx[qh++ & 63] = x;
      return; }
    case 0x40070044: APB(0x4007003c) &= ~v; return;
    case 0x40070038: APB(b) = v; return;
    case 0x400b0010: case 0x400b0014: case 0x400b0018: case 0x400b001c: alarm_[(b >> 2 & 7) - 4] = v; armed |= 1u << ((b >> 2 & 7) - 4); return;
    case 0x400b0020: armed &= ~v; return;  case 0x400b003c: tintr &= ~v; return;  case 0x400b0040: tinte = v; return;
  }
  APB(b) = v;
}
static u32 rd(u32 a, int n) {
  u8 *p = (u8 *)memp(a, n, 0); if (!p) { if (a & (n - 1)) die("周辺回路へのそろっていないアクセス", a); u32 v = io_rd(a) >> (a & 3) * 8; return n == 4 ? v : v & ((1u << n * 8) - 1); }
  u32 v = 0; memcpy(&v, p, n); return v;
}
static u32 exrd(u32 a, int n) {                       // 排他の読み込み。外へ出す設定だと、SRAM 以外では成功しない
  if (actlr >> 29 & 1 && a - 0x20000000u >= SRAM_SZ) die("SRAM の外の LDREX", a);
  excl = 1; return rd(a, n);
}
static void wr(u32 a, u32 v, int n) { u8 *p = (u8 *)memp(a, n, 1); if (p) memcpy(p, &v, n); else io_wr(a, v, n); }

#include "hstx.h"
// ---- ブート ROM の、フラッシュの関数。0x130 から 2 バイトおきに置く
static const char romfn[6][3] = {"IF", "EX", "RE", "RP", "FC", "CX"};
static void save(void) { FILE *f; if (getenv("SAVE") && (f = fopen(getenv("SAVE"), "wb"))) fwrite(flash, 1, FLASH_SZ, f), fclose(f); }   // 電源を切った後のフラッシュ
static void romflash(int k) {
  u32 a = r[0], n = r[k == 2 ? 1 : 2];
  if (!(cpacr >> 14 & 3)) die("ROM の関数が使う RCP が、止められている", k);
  if (k == 1) noxip = 1, flushed = 0, psram_on = 0, qn = 0;                  // PSRAM も 1 ビットの動作に戻る
  if (k == 4) flushed = 1;
  if (k == 5) noxip = 0;
  if (k != 2 && k != 3) return;
  if (!noxip || !primask) die("フラッシュを書く準備ができていない", a);
  if (a + n > FLASH_SZ || !n || (a | n) & (k == 2 ? 4095 : 255)) die("フラッシュの書く場所がおかしい", a);
  static int ops, ers; int cutat = getenv("CUT") ? atoi(getenv("CUT")) : 0;
  ops++; ers += k == 2;
  if (cutat > 0 ? ops == cutat : k == 2 && ers == -cutat) {   // CUT=n: n 回目の書き込みか消去の途中で、電源が切れる。負の数なら、n 回目の消去
    srand(abs(cutat)); for (u32 i = 0; i < n; i++) if (k == 2) flash[a + i] |= rand() % 4 ? rand() : 255; else if (i < n / 2) flash[a + i] &= rd(r[1] + i, 1);
    save(); fprintf(stderr, "\n[emu] %s の途中で電源を切りました: %06x\n", k == 2 ? "消去" : "書き込み", a); exit(0);
  }
  u32 t0 = us();
  if (k == 2) { memset(flash + a, 255, n); nerase += n >> 16; cyc += (u64)(n >> 16) * 150000 * MHZ + (u64)(n >> 12 & 15) * 45000 * MHZ; }   // 64 KB で 150 ms、4 KB で 45 ms
  else { for (u32 i = 0; i < n; i++) flash[a + i] &= rd(r[1] + i, 1); nprog += n >> 8; cyc += (u64)(n >> 8) * 400 * MHZ; }               // 1 ページ 0.4 ms。1 を 0 にするだけ
  for (int i = 0; i < 4; i++) if (armed >> i & 1 && alarm_[i] - t0 <= us() - t0) tintr |= 1u << i, armed &= ~(1u << i);   // 待っている間も時計は動き、鳴った印が残る
  run1(); usbrun();                                    // その間も、コア 1 と、USB の先の PC は動いている
}

// ---- 例外
static int exprio(int e) { return e == 2 ? -2 : e == 3 ? -1 : e < 16 ? ((u8 *)shpr)[e - 4] & 0xf0 : prio[e - 16] & 0xf0; }
static int curprio(void) {
  int p = 256; for (int e = 2; e < 16; e++) if (sysact >> e & 1 && exprio(e) < p) p = exprio(e);
  for (int i = 0; i < 64; i++) if (act[i / 32] >> i % 32 & 1 && exprio(16 + i) < p) p = exprio(16 + i);
  if (basepri && (int)(basepri & 0xf0) < p) p = basepri & 0xf0;
  if (primask && p > 0) p = 0;
  if (faultmask && p > -1) p = -1;
  return p;
}
static u32 xpsr(void) { return N << 31 | Z << 30 | C << 29 | V << 28 | (itstate & 3) << 25 | (itstate >> 2) << 10 | 1u << 24 | ipsr; }
static void setpsr(u32 v) { N = v >> 31; Z = v >> 30 & 1; C = v >> 29 & 1; V = v >> 28 & 1; itstate = (v >> 25 & 3) | (v >> 10 & 63) << 2; }
static void enter(int e, u32 ret) {
  int psp = SPI; sp_[psp] = r[13]; u32 sp = sp_[psp], al = sp >> 2 & 1; sp = (sp & ~7u) - 32;
  u32 f[8] = {r[0], r[1], r[2], r[3], r[12], r[14], ret, xpsr() | al << 9}; for (int i = 0; i < 8; i++) wr(sp + i * 4, f[i], 4);
  if (fault_ex) die("例外の入り口でスタックに書けない", sp);
  sp_[psp] = sp; r[14] = 0xffffffe1u | 0x10 | (ipsr ? 0 : 8) | (psp ? 4 : 0) | 0;
  ipsr = e; if (e < 16) sysact |= 1u << e; else act[(e - 16) / 32] |= 1u << (e - 16) % 32;
  control &= ~2u; itstate = 0; excl = 0; r[13] = sp_[0]; r[15] = rd(vtor + e * 4, 4); if (!(r[15] & 1)) die("例外の飛び先", r[15]); r[15] &= ~1u; sleeping = 0;
}
static void leave(u32 lr) {
  if ((lr | 0xc) != 0xfffffffd) die("EXC_RETURN", lr);
  int e = ipsr; if (e < 16) sysact &= ~(1u << e); else act[(e - 16) / 32] &= ~(1u << (e - 16) % 32);
  if (e != 2) faultmask = 0;
  sp_[0] = r[13]; int psp = lr >> 2 & 1; u32 sp = sp_[psp], f[8]; for (int i = 0; i < 8; i++) f[i] = rd(sp + i * 4, 4);
  if (fault_ex) die("例外の出口でスタックを読めない", sp);
  sp_[psp] = sp + 32 + (f[7] >> 9 & 1) * 4; ipsr = f[7] & 511; control = (control & ~2u) | psp << 1;
  if ((lr >> 3 & 1) != !ipsr) die("例外から戻る先のモード", lr);
  r[0] = f[0]; r[1] = f[1]; r[2] = f[2]; r[3] = f[3]; r[12] = f[4]; r[14] = f[5]; r[15] = f[6] & ~1u; setpsr(f[7]); excl = 0;
  r[13] = sp_[psp];
}
static int pickirq(void) {
  int best = 0, bp = 256;
  if (syspend) for (int e = 2; e < 16; e++) if (syspend >> e & 1 && exprio(e) < bp) bp = exprio(e), best = e;
  for (int w = 0; w < 2; w++) if (pend[w] & en[w]) for (int i = 0; i < 32; i++) if ((pend[w] & en[w]) >> i & 1 && exprio(16 + w * 32 + i) < bp) bp = exprio(16 + w * 32 + i), best = 16 + w * 32 + i;
  return best && bp < (basepri || primask || faultmask || ipsr ? curprio() : 256) ? best : 0;
}
static void tick(void) {                               // まとめて進める周辺回路
  if (syst_csr & 1 && cyc >= syst_next) { syst_csr |= 1 << 16; if (syst_csr & 2) syspend |= 1 << 15; syst_next += syst_rvr + 1; if (syst_next <= cyc) syst_next = cyc + syst_rvr + 1; }   // CPU の中の時計。コア 1 の FreeRTOS が使う
  u32 t = us(), p0 = pend[0], p1 = pend[1]; if (bell[cur]) pend[0] |= 1u << 26;
  if (smp && (nfifo[cur] | fwof[cur] | froe[cur])) pend[0] |= 1u << 25;
  if (cur && !smp) { for (int i = 0; i < 4; i++) { if (armed1 >> i & 1 && (s32)(t - alarm1[i]) >= 0 && t - alarm1[i] < 1000) tintr1 |= 1u << i, armed1 &= ~(1u << i); if ((tintr1 & tinte1) >> i & 1) pend[0] |= 1u << (4 + i); } return; }
  for (int i = 0; i < 4; i++) if (armed >> i & 1 && (s32)(t - alarm_[i]) >= 0 && t - alarm_[i] < 100000) tintr |= 1u << i, armed &= ~(1u << i);
  for (int i = 0; i < 4; i++) if ((tintr & tinte) >> i & 1) pend[0] |= 1u << i;
  if (in && *in == 2) { if (!w2) w2 = cyc;      // 文字 0x02 は、プロンプトが出るまで待つ印。3 秒待っても出なければ Ctrl-C を送る
    if ((last2 & 0xffff) == 0x2320 && cyc > lastout + MHZ * 20000ull && cyc > w2 + MHZ * 20000ull) in++, w2 = 0; else if (cyc > w2 + MHZ * 3000000ull && !rxfull) { rxd = 3; rxfull = 1; APB(0x4007003c) |= 0x50; w2 = cyc; fputs("<<^C>>", stdout); } }
  if (in && *in && *in != 2 && !rxfull && cyc > rxnext && cyc > 3ull * MHZ * 1000000) { if (*in == 1) { in++; rxnext = cyc + MHZ * 500000ull; return; }   // 文字 0x01 は、0.5 秒待つ印
    rxd = (u8)*in++; rxfull = 1; rxnext = cyc + MHZ * 87; APB(0x4007003c) |= 0x50; }
  if (uart_ris() & APB(0x40070038)) pend[1] |= 2;
  if (usbints() & UR(0x90)) pend[0] |= 1u << 14;
  if (smp) pend[0] = p0 | (pend[0] & ~act[0]), pend[1] = p1 | (pend[1] & ~act[1]);   // 処理の途中の割り込みは、もう一度は受け付けない
}

// ---- 命令
static void nz(u32 v) { N = v >> 31; Z = !v; }
static u32 addc(u32 a, u32 b, u32 c, int s) { u64 u = (u64)a + b + c; u32 x = u; if (s) { nz(x); C = u >> 32; V = (~(a ^ b) & (a ^ x)) >> 31; } return x; }
static u32 shc;                                        // シフトの桁あふれ
static u32 shift(u32 v, int t, u32 n) {
  shc = C; if (!n) return v;
  switch (t) {
    case 0: shc = n <= 32 ? (v >> (32 - n)) & 1 : 0; return n < 32 ? v << n : 0;
    case 1: shc = n <= 32 ? v >> (n - 1) & 1 : 0; return n < 32 ? v >> n : 0;
    case 2: if (n > 31) n = 32; shc = (u32)((s32)v >> (n - 1)) & 1; return n == 32 ? (u32)((s32)v >> 31) : (u32)((s32)v >> n);
    default: n &= 31; if (n) v = v >> n | v << (32 - n); shc = v >> 31; return v;
  }
}
static u32 shimm(u32 v, int t, u32 n) { if (!n) { if (t == 1 || t == 2) n = 32; else if (t == 3) { shc = v & 1; return v >> 1 | C << 31; } } return shift(v, t, n); }
static u32 expimm(u32 i) {
  u32 b = i & 255; shc = C;
  if (i >> 10 == 0) switch (i >> 8 & 3) { case 0: return b; case 1: return b << 16 | b; case 2: return b << 24 | b << 8; default: return b * 0x01010101u; }
  u32 v = 128 | (i & 127), n = i >> 7; v = v >> n | v << (32 - n); shc = v >> 31; return v;
}
static int cond(int c) {
  int t; switch (c >> 1) { case 0: t = Z; break; case 1: t = C; break; case 2: t = N; break; case 3: t = V; break; case 4: t = C && !Z; break; case 5: t = N == V; break; case 6: t = N == V && !Z; break; default: return 1; }
  return t ^ (c & 1);
}
static void bx(u32 a) { if (a >= 0xffffff00u && ipsr) { leave(a); npc = r[15]; return; } if (!(a & 1)) die("Arm 状態への分岐", a); npc = a & ~1u; }
static void setr(int d, u32 v) { if (d == 15) bx(v | 1); else r[d] = d == 13 ? v & ~3u : v; }
static void ldr15(int d, u32 v) { if (d == 15) bx(v); else r[d] = v; }
#define UNDEF(x) do { cfsr |= 1 << 16; if (!(shcsr >> 18 & 1)) die("未対応の命令", x); if (!trace_faults++) fprintf(stderr, "\n[emu] 未対応の命令 %08x pc=%08x\n", x, ipc); fault_ex = 6; return; } while (0)
static u32 mrs(int s) {
  switch (s) { case 0 ... 3: return xpsr() & (s == 0 || s == 2 ? 0xf8000000u : 0xf80001ffu); case 5: case 7: return ipsr;
    case 8: return SPI ? sp_[0] : r[13]; case 9: return SPI ? r[13] : sp_[1]; case 10: case 11: return splim[s - 10]; case 16: return primask; case 17: return basepri; case 19: return faultmask; case 20: return control; } return 0;
}
static void msr(int s, u32 v) {
  if (s < 4) { N = v >> 31; Z = v >> 30 & 1; C = v >> 29 & 1; V = v >> 28 & 1; return; }
  if (!ipsr && control & 1) return;
  switch (s) { case 8: if (SPI) sp_[0] = v; else r[13] = v; break; case 9: if (SPI) r[13] = v; else sp_[1] = v; break; case 16: primask = v & 1; break;
    case 10: case 11: splim[s - 10] = v & ~7u; break; case 17: basepri = v & 255; break; case 18: if ((v & 255) && (!basepri || (v & 255) < basepri)) basepri = v & 255; break; case 19: faultmask = v & 1; break;
    case 20: if (!ipsr) { sp_[SPI] = r[13]; control = v & 3; r[13] = sp_[SPI]; } else control = (control & 2) | (v & 1); break; }
}
static u32 rot(u32 v, int n) { n &= 31; return n ? v >> n | v << (32 - n) : v; }
static u32 ext(int op, u32 v) { switch (op) { case 0: return (s32)(int16_t)v; case 1: return v & 0xffff; case 2: return ((u32)(int8_t)(v >> 16) & 0xffff) << 16 | ((u32)(int8_t)v & 0xffff); case 3: return v & 0xff00ff; case 4: return (s32)(int8_t)v; default: return v & 255; } }

static void t16(u32 i, int s) {                        // s = フラグを変える (IT の外)
  u32 a, v; int d = i & 7, n = i >> 3 & 7, m = i >> 6 & 7, k = i >> 8 & 7;
  switch (i >> 11) {
    case 0: case 1: case 2: v = shimm(r[n], i >> 11, i >> 6 & 31); r[d] = v; if (s) nz(v), C = shc; return;
    case 3: v = i >> 10 & 1 ? (u32)m : r[m]; r[d] = i >> 9 & 1 ? addc(r[n], ~v, 1, s) : addc(r[n], v, 0, s); return;
    case 4: r[k] = i & 255; if (s) nz(r[k]); return;  case 5: addc(r[k], ~(i & 255), 1, 1); return;
    case 6: r[k] = addc(r[k], i & 255, 0, s); return;  case 7: r[k] = addc(r[k], ~(i & 255), 1, s); return;
    case 8:
      if (!(i >> 10 & 1)) {
        u32 x = r[d], y = r[n];
        switch (i >> 6 & 15) {
          case 0: v = x & y; break;  case 1: v = x ^ y; break;
          case 2: case 3: case 4: case 7: v = shift(x, (i >> 6 & 15) == 7 ? 3 : (i >> 6 & 15) - 2, y & 255); r[d] = v; if (s) nz(v), C = shc; return;
          case 5: r[d] = addc(x, y, C, s); return;  case 6: r[d] = addc(x, ~y, C, s); return;
          case 8: nz(x & y); return;  case 9: r[d] = addc(~y, 0, 1, s); return;  case 10: addc(x, ~y, 1, 1); return;  case 11: addc(x, y, 0, 1); return;
          case 12: v = x | y; break;  case 13: v = x * y; break;  case 14: v = x & ~y; break;  default: v = ~y;
        }
        r[d] = v; if (s) nz(v); return;
      }
      d |= i >> 4 & 8; m = i >> 3 & 15; v = m == 15 ? ipc + 4 : r[m];
      switch (i >> 8 & 3) {
        case 0: setr(d, (d == 15 ? ipc + 4 : r[d]) + v); return;  case 1: addc(r[d], ~v, 1, 1); return;  case 2: setr(d, v); return;
        default: if (i >> 7 & 1) r[14] = npc | 1; bx(v); return;
      }
    case 9: r[k] = rd((ipc + 4 & ~3u) + (i & 255) * 4, 4); return;
    case 10: case 11: a = r[n] + r[m];
      switch (i >> 9 & 7) { case 0: wr(a, r[d], 4); return; case 1: wr(a, r[d], 2); return; case 2: wr(a, r[d], 1); return; case 3: v = (s32)(int8_t)rd(a, 1); break;
        case 4: v = rd(a, 4); break; case 5: v = rd(a, 2); break; case 6: v = rd(a, 1); break; default: v = (s32)(int16_t)rd(a, 2); } if (!fault_ex) r[d] = v; return;
    case 12: wr(r[n] + (i >> 6 & 31) * 4, r[d], 4); return;  case 13: v = rd(r[n] + (i >> 6 & 31) * 4, 4); if (!fault_ex) r[d] = v; return;
    case 14: wr(r[n] + (i >> 6 & 31), r[d], 1); return;  case 15: v = rd(r[n] + (i >> 6 & 31), 1); if (!fault_ex) r[d] = v; return;
    case 16: wr(r[n] + (i >> 6 & 31) * 2, r[d], 2); return;  case 17: v = rd(r[n] + (i >> 6 & 31) * 2, 2); if (!fault_ex) r[d] = v; return;
    case 18: wr(r[13] + (i & 255) * 4, r[k], 4); return;  case 19: r[k] = rd(r[13] + (i & 255) * 4, 4); return;
    case 20: r[k] = (ipc + 4 & ~3u) + (i & 255) * 4; return;  case 21: r[k] = r[13] + (i & 255) * 4; return;
    case 22: case 23:
      if ((i & 0xf500) == 0xb100) { if ((r[d] != 0) == (i >> 11 & 1)) npc = ipc + 4 + ((i >> 3 & 31) << 1 | (i >> 9 & 1) << 6); return; }
      switch (i >> 8 & 15) {
        case 0: r[13] += (i >> 7 & 1 ? -1 : 1) * (i & 127) * 4; return;
        case 2: v = r[n]; r[d] = (i >> 6 & 3) == 0 ? (u32)(int16_t)v : (i >> 6 & 3) == 1 ? (u32)(int8_t)v : (i >> 6 & 3) == 2 ? v & 0xffff : v & 255; return;
        case 4: case 5: { u32 l = i & 255, c = __builtin_popcount(l) + (i >> 8 & 1); a = r[13] - c * 4; u32 q = a; for (int j = 0; j < 8; j++) if (l >> j & 1) wr(q, r[j], 4), q += 4; if (i >> 8 & 1) wr(q, r[14], 4); r[13] = a; return; }
        case 6: if ((i & 0xffe8) == 0xb660) { if (ipsr || !(control & 1)) { if (i & 2) primask = i >> 4 & 1; if (i & 1) faultmask = i >> 4 & 1; } return; } UNDEF(i);
        case 10: v = r[n]; if ((i >> 6 & 3) == 0) v = __builtin_bswap32(v); else if ((i >> 6 & 3) == 1) v = rot(__builtin_bswap32(v), 16); else if ((i >> 6 & 3) == 3) v = (s32)(int16_t)__builtin_bswap16(v); else UNDEF(i); r[d] = v; return;
        case 12: case 13: { u32 l = i & 255; a = r[13]; for (int j = 0; j < 8; j++) if (l >> j & 1) r[j] = rd(a, 4), a += 4; u32 t = 0; if (i >> 8 & 1) t = rd(a, 4), a += 4; r[13] = a; if (i >> 8 & 1) bx(t); return; }
        case 14: die("BKPT", i & 255);
        case 15: if (i & 15) { itstate = i & 255; return; } if ((i >> 4 & 15) == 3 || (i >> 4 & 15) == 2) sleeping = (i >> 4 & 15) == 3; return;
      } UNDEF(i);
    case 24: a = r[k]; for (int j = 0; j < 8; j++) if (i >> j & 1) wr(a, r[j], 4), a += 4; r[k] = a; return;
    case 25: a = r[k]; for (int j = 0; j < 8; j++) if (i >> j & 1) { v = rd(a, 4); if (fault_ex) return; r[j] = v; a += 4; } if (!(i >> k & 1)) r[k] = a; return;
    case 26: case 27: k = i >> 8 & 15; if (k == 14) UNDEF(i); if (k == 15) { fault_ex = 11; return; } if (cond(k)) npc = ipc + 4 + (s32)(int8_t)i * 2; return;
    case 28: npc = ipc + 4 + ((s32)(i << 21) >> 20); return;
  } UNDEF(i);
}
static u32 dp(int op, u32 a, u32 b, int s, int d, int n) {
  u32 v; switch (op) {
    case 0: v = a & b; break;  case 1: v = a & ~b; break;  case 2: v = n == 15 ? b : a | b; break;  case 3: v = n == 15 ? ~b : a | ~b; break;  case 4: v = a ^ b; break;
    case 8: return addc(a, b, 0, s);  case 10: return addc(a, b, C, s);  case 11: return addc(a, ~b, C, s);  case 13: return addc(a, ~b, 1, s);  case 14: return addc(~a, b, 1, s);
    default: fault_ex = 6; cfsr |= 1 << 16; return 0; }
  if (s) nz(v), C = shc; return v;
}
// ---- 小数の回路 (FPU)。float だけ。使っていない命令は、未対応と知らせて止まる
#include <math.h>
static float fs[32]; static u32 fpscr;
static int fpu(u32 i) {                                // 実行したら 1
  int dbl = i >> 8 & 1, n = i >> 16 & 15, t = i >> 12 & 15, d = t << 1 | (i >> 22 & 1), a = n << 1 | (i >> 7 & 1), m = (i & 15) << 1 | (i >> 5 & 1);
  if (!(cpacr >> 20 & 3)) return 0;
  if ((i >> 25 & 7) == 6) {                            // 読み書き
    int L = i >> 20 & 1, W = i >> 21 & 1, U = i >> 23 & 1, P = i >> 24 & 1, c = i & 255; u32 ad;
    if (dbl) d = (t | (i >> 18 & 16)) * 2; if (!P && !U) return 0; if (d + (P && !W ? dbl + 1 : c) > 32) return 0;
    if (P && !W) ad = (n == 15 ? ipc + 4 & ~3u : r[n]) + (U ? c * 4 : -c * 4), c = dbl + 1; else { ad = P ? r[n] - c * 4 : r[n]; if (W) r[n] += U ? c * 4 : -c * 4; }
    for (int k = 0; k < c; k++, ad += 4) { u32 v; if (L) v = rd(ad, 4), memcpy(&fs[d + k], &v, 4); else memcpy(&v, &fs[d + k], 4), wr(ad, v, 4); }
    return 1;
  }
  if (!dbl && i >> 28 == 15 && !(i >> 4 & 1)) {        // 選ぶ、大きい方・小さい方、丸める
    float x = fs[a], y = fs[m]; int o7 = i >> 7 & 1, o6 = i >> 6 & 1;
    if (!(i >> 23 & 1)) { static const u8 K[4] = {0, 6, 10, 12}; if (o6) return 0; fs[d] = cond(K[i >> 20 & 3]) ? x : y; return 1; }
    if ((i >> 20 & 3) == 0) { fs[d] = o6 ? fminf(x, y) : fmaxf(x, y); return 1; }
    if ((i >> 20 & 3) != 3 || !o6 || n < 8) return 0;
    double z = (n & 3) == 0 ? round(y) : (n & 3) == 1 ? rint(y) : (n & 3) == 2 ? ceil(y) : floor(y); if (n < 12) { fs[d] = z; return 1; }
    u32 v = y != y ? 0 : o7 ? (u32)(s32)(z > 2147483647. ? 2147483647. : z < -2147483648. ? -2147483648. : z) : z < 0 ? 0 : z > 4294967295. ? ~0u : (u32)z; memcpy(&fs[d], &v, 4); return 1;
  }
  if (dbl || i >> 28 != 14) return 0;
  if (i >> 4 & 1) {                                    // CPU との受け渡し
    int o = i >> 21 & 7; if (o == 0) { if (i >> 20 & 1) memcpy(&r[t], &fs[a], 4); else memcpy(&fs[a], &r[t], 4); return 1; }
    if (o == 7 && n == 1) { if (!(i >> 20 & 1)) fpscr = r[t]; else if (t == 15) N = fpscr >> 31, Z = fpscr >> 30 & 1, C = fpscr >> 29 & 1, V = fpscr >> 28 & 1; else r[t] = fpscr; return 1; }
    return 0;
  }
  float x = fs[a], y = fs[m]; int o6 = i >> 6 & 1;
  switch (i >> 20 & 11) {
    case 1: fs[d] = -fs[d] + (o6 ? -x * y : x * y); return 1;  case 9: fs[d] = fmaf(o6 ? -x : x, y, -fs[d]); return 1;
    case 0: fs[d] += (float)(o6 ? -x * y : x * y); return 1;  case 2: { volatile float q = x * y; fs[d] = o6 ? -q : q; return 1; }
    case 3: fs[d] = o6 ? x - y : x + y; return 1;  case 8: fs[d] = x / y; return 1;  case 10: fs[d] = fmaf(o6 ? -x : x, y, fs[d]); return 1;
    case 11: { int o7 = i >> 7 & 1;
      if (!o6) { u32 b = n << 4 | (i & 15), v = (b >> 7) << 31 | (b >> 6 & 1 ? 0x1fu : 0x20u) << 25 | (b & 63) << 19; memcpy(&fs[d], &v, 4); return 1; }
      switch (n) { case 0: fs[d] = o7 ? fabsf(y) : y; return 1;  case 1: fs[d] = o7 ? sqrtf(y) : -y; return 1;
        case 4: case 5: { float z = fs[d], w = n == 5 ? 0 : y; fpscr = (fpscr & 0xfffffff) | (z != z || w != w ? 3u : z == w ? 6u : z < w ? 8u : 2u) << 28; return 1; }
        case 6: fs[d] = o7 ? truncf(y) : rintf(y); return 1;  case 7: if (o7) return 0; fs[d] = rintf(y); return 1;
        case 8: { u32 v; memcpy(&v, &y, 4); fs[d] = o7 ? (float)(s32)v : (float)v; return 1; }
        case 12: case 13: { double z = o7 ? trunc(y) : rint(y); u32 v = y != y ? 0 : n == 13 ? (u32)(s32)(z > 2147483647. ? 2147483647. : z < -2147483648. ? -2147483648. : z) : z < 0 ? 0 : z > 4294967295. ? ~0u : (u32)z; memcpy(&fs[d], &v, 4); return 1; } } }
  }
  return 0;
}
static void t32(u32 i) {
  int n = i >> 16 & 15, d = i >> 8 & 15, t = i >> 12 & 15, m = i & 15; u32 a, v;
  if ((i >> 25 & 0x7f) == 0x74) {                      // 複数の読み書き、2 語、排他、表の分岐
    if (!(i >> 22 & 1)) {
      int L = i >> 20 & 1, W = i >> 21 & 1, dec = (i >> 23 & 3) == 2; u32 l = i & 0xffff, c = __builtin_popcount(l), base = r[n];
      if ((i >> 23 & 3) == 0 || (i >> 23 & 3) == 3) UNDEF(i);
      a = dec ? base - c * 4 : base; u32 end = dec ? a : base + c * 4, pcv = 0;
      for (int j = 0; j < 16; j++) if (l >> j & 1) { if (L) { v = rd(a, 4); if (fault_ex) return; if (j == 15) pcv = v; else if (j == 13) UNDEF(i); else r[j] = v; } else { wr(a, r[j], 4); if (fault_ex) return; } a += 4; }
      if (W && !(L && l >> n & 1)) r[n] = end;
      if (L && l >> 15) bx(pcv); return;
    }
    if (!(i >> 24 & 1) && !(i >> 21 & 1)) {
      if (!(i >> 23 & 1)) {                            // LDREX/STREX (語)、TT
        if (t == 15) { r[d] = 1u << 22; return; }      // TT: いつもセキュア側
        a = r[n] + (i & 255) * 4; if (i >> 20 & 1) { v = exrd(a, 4); if (!fault_ex) r[t] = v; } else { if (excl) { wr(a, r[t], 4); r[d] = 0; } else r[d] = 1; excl = 0; } return;
      }
      int o = i >> 4 & 15, L = i >> 20 & 1; a = r[n];
      if (o < 2 && L) { v = o ? rd((n == 15 ? ipc + 4 : a) + r[m] * 2, 2) : rd((n == 15 ? ipc + 4 : a) + r[m], 1); npc = ipc + 4 + v * 2; return; }
      int z = 1 << (o & 3); if ((o & 3) == 3) UNDEF(i);
      if (o < 8) { if (o < 4) UNDEF(i); if (L) { v = exrd(a, z); if (!fault_ex) r[t] = v; } else { if (excl) wr(a, r[t], z), r[m] = 0; else r[m] = 1; excl = 0; } return; }
      if (o < 12) { if (L) { v = rd(a, z); if (!fault_ex) r[t] = v; } else wr(a, r[t], z); return; }          // LDA/STL
      if (L) { v = exrd(a, z); if (!fault_ex) r[t] = v; } else { if (excl) wr(a, r[t], z), r[m] = 0; else r[m] = 1; excl = 0; } return;
    }
    u32 off = (i & 255) * 4, b = n == 15 ? ipc + 4 & ~3u : r[n], x = i >> 23 & 1 ? b + off : b - off; a = i >> 24 & 1 ? x : b;       // LDRD/STRD
    if (a & 3) die("LDRD/STRD のそろえ方", a);
    if (i >> 20 & 1) { v = rd(a, 4); u32 w = rd(a + 4, 4); if (fault_ex) return; r[t] = v; r[d] = w; } else wr(a, r[t], 4), wr(a + 4, r[d], 4);
    if (i >> 21 & 1 && !fault_ex) r[n] = x; return;
  }
  if ((i >> 25 & 0x7f) == 0x75) {                      // レジスターの計算
    int op = i >> 21 & 15, s = i >> 20 & 1; u32 b = shimm(r[m], i >> 4 & 3, (i >> 10 & 0x1c) | (i >> 6 & 3)); if (op == 6) { r[d] = i >> 5 & 1 ? (r[n] & 0xffff0000u) | (b & 0xffff) : (b & 0xffff0000u) | (r[n] & 0xffff); return; }
    v = dp(op, n == 15 ? 0 : r[n], b, s, d, n); if (fault_ex) UNDEF(i); if (!(d == 15 && s)) setr(d, v); return;
  }
  if ((i >> 27) == 0x1e && !(i >> 15 & 1)) {
    u32 imm = (i >> 15 & 0x800) | (i >> 4 & 0x700) | (i & 255);
    if (!(i >> 25 & 1)) { u32 b = expimm(imm); int s = i >> 20 & 1; v = dp(i >> 21 & 15, n == 15 ? 0 : r[n], b, s, d, n); if (fault_ex) UNDEF(i); if (!(d == 15 && s)) setr(d, v); return; }
    u32 b = n == 15 ? ipc + 4 & ~3u : r[n], w = i & 31, l = (i >> 10 & 0x1c) | (i >> 6 & 3);
    switch (i >> 20 & 31) {
      case 0: r[d] = b + imm; return;  case 10: r[d] = b - imm; return;  case 4: r[d] = imm | n << 12; return;  case 12: r[d] = (r[d] & 0xffff) | (imm | n << 12) << 16; return;
      case 20: r[d] = (s32)(r[n] << (31 - l - w)) >> (31 - w); return;  case 28: r[d] = r[n] << (31 - l - w) >> (31 - w); return;
      case 22: { u32 k = (w - l == 31 ? ~0u : (1u << (w - l + 1)) - 1) << l; r[d] = (r[d] & ~k) | ((n == 15 ? 0 : r[n] << l) & k); return; }
      case 16: case 18: case 24: case 26: { u32 x = shift(r[n], i >> 21 & 1 ? 2 : 0, l); int sg = !(i >> 23 & 1); if (sg) { s32 hi = (1 << w) - 1, lo = -(1 << w); s32 y = x; r[d] = y > hi ? hi : y < lo ? lo : y; } else { u32 hi = (1u << w) - 1; s32 y = x; r[d] = y < 0 ? 0 : (u32)y > hi ? hi : (u32)y; } return; }
    } UNDEF(i);
  }
  if ((i >> 27) == 0x1e) {                             // 分岐と制御
    if (i >> 12 & 1 || i >> 14 & 1) {
      if (!(i >> 12 & 1)) UNDEF(i);
      u32 S = i >> 26 & 1, j1 = i >> 13 & 1, j2 = i >> 11 & 1; s32 o = (s32)((S << 24 | (!(j1 ^ S)) << 23 | (!(j2 ^ S)) << 22 | (i >> 16 & 0x3ff) << 12 | (i & 0x7ff) << 1) << 7) >> 7;
      if (i >> 14 & 1) r[14] = npc | 1; npc = ipc + 4 + o; return;
    }
    if ((i >> 23 & 7) != 7) { s32 o = (s32)((i >> 26 & 1) << 20 | (i >> 11 & 1) << 19 | (i >> 13 & 1) << 18 | (i >> 16 & 63) << 12 | (i & 0x7ff) << 1) << 11 >> 11; if (cond(i >> 22 & 15)) npc = ipc + 4 + o; return; }
    switch (i >> 20 & 0x7f) {
      case 0x38: case 0x39: msr(i & 255, r[n]); return;  case 0x3e: case 0x3f: r[d] = mrs(i & 255); return;
      case 0x3a: if ((i & 0xff) == 3) sleeping = 1; return;
      case 0x3b: if ((i >> 4 & 15) == 2) excl = 0; return;                                 // CLREX、DSB、DMB、ISB
    } UNDEF(i);
  }
  if ((i >> 25 & 0x7f) == 0x7c) {                      // 1 つの読み書き
    int z = 1 << (i >> 21 & 3), L = i >> 20 & 1, sg = i >> 24 & 1; if (z == 8) UNDEF(i); u32 b = r[n], x = 0; int wb = 0;
    if (n == 15) { b = ipc + 4 & ~3u; a = i >> 23 & 1 ? b + (i & 0xfff) : b - (i & 0xfff); }
    else if (i >> 23 & 1) a = b + (i & 0xfff);
    else if (!(i >> 11 & 1)) { if (i >> 6 & 63) UNDEF(i); a = b + (r[m] << (i >> 4 & 3)); }
    else { x = i >> 9 & 1 ? b + (i & 255) : b - (i & 255); wb = i >> 8 & 1; a = i >> 10 & 1 ? x : b; }
    if (!L) { wr(a, r[t], z); if (wb && !fault_ex) r[n] = x; return; }
    if (t == 15 && z != 4) return;                     // PLD
    v = rd(a, z); if (fault_ex) return; if (sg) v = z == 1 ? (u32)(int8_t)v : (u32)(int16_t)v; if (wb) r[n] = x; ldr15(t, v); return;
  }
  if ((i >> 24) == 0xfa) {
    if (!(i >> 23 & 1) && !(i >> 7 & 1)) { v = shift(r[n], i >> 21 & 3, r[m] & 255); r[d] = v; if (i >> 20 & 1) nz(v), C = shc; return; }
    if (!(i >> 23 & 1)) { v = ext(i >> 20 & 7, rot(r[m], (i >> 4 & 3) * 8)); if (n != 15) v = (i >> 20 & 7) == 2 || (i >> 20 & 7) == 3 ? ((r[n] + v) & 0xffff) | ((r[n] & 0xffff0000u) + (v & 0xffff0000u)) : r[n] + v; r[d] = v; return; }
    v = r[m]; switch ((i >> 20 & 7) << 4 | (i >> 4 & 15)) {
      case 0x18: r[d] = __builtin_bswap32(v); return;  case 0x19: r[d] = rot(__builtin_bswap32(v), 16); return;
      case 0x1a: { u32 x = 0; for (int j = 0; j < 32; j++) x |= (v >> j & 1) << (31 - j); r[d] = x; return; }
      case 0x1b: r[d] = (s32)(int16_t)__builtin_bswap16(v); return;  case 0x38: r[d] = v ? __builtin_clz(v) : 32; return;
    } UNDEF(i);
  }
  if ((i >> 23) == 0x1f6) {
    if ((i >> 20 & 7) == 0) { v = r[n] * r[m]; r[d] = t == 15 ? v : i >> 4 & 1 ? r[t] - v : r[t] + v; return; }
    if ((i >> 20 & 7) == 1) { s32 x = (int16_t)(r[n] >> (i >> 5 & 1) * 16), y = (int16_t)(r[m] >> (i >> 4 & 1) * 16); r[d] = x * y + (t == 15 ? 0 : r[t]); return; }
    UNDEF(i);
  }
  if ((i >> 23) == 0x1f7) {
    u64 x; switch ((i >> 20 & 7) << 4 | (i >> 4 & 15)) {
      case 0x00: x = (u64)((int64_t)(s32)r[n] * (s32)r[m]); break;  case 0x20: x = (u64)r[n] * r[m]; break;
      case 0x40: x = (u64)((int64_t)(s32)r[n] * (s32)r[m]) + ((u64)r[d] << 32 | r[t]); break;  case 0x60: x = (u64)r[n] * r[m] + ((u64)r[d] << 32 | r[t]); break;
      case 0x66: x = (u64)r[n] * r[m] + r[d] + r[t]; break;
      case 0x1f: r[d] = r[m] ? r[m] == ~0u && r[n] == 0x80000000u ? r[n] : (u32)((s32)r[n] / (s32)r[m]) : 0; return;  case 0x3f: r[d] = r[m] ? r[n] / r[m] : 0; return;
      default: UNDEF(i);
    } r[t] = x; r[d] = x >> 32; return;
  }
  if ((i & 0xec000000u) == 0xec000000u && (i >> 9 & 7) == 5 && fpu(i)) return;
  if ((i & 0xec000000u) == 0xec000000u && (i >> 8 & 15) < 8 && cpacr >> (i >> 7 & 30) & 3) return;   // GPIO や DCP のコプロセッサーは、何もしない
  UNDEF(i);
}
static void step(void) {                               // 今のコアで、1 命令進める
  static u32 romcode;
  if (!(cyc & 31) || sleeping) {
    tick(); if (sleeping && !(pend[0] & en[0]) && !(pend[1] & en[1]) && !syspend) { cyc = (cyc | 31) + 1; return; }
    sleeping = 0;
  }
  int e; if ((syspend || pend[0] & en[0] || pend[1] & en[1]) && (e = pickirq())) {
    if (e < 16) syspend &= ~(1u << e); else pend[(e - 16) / 32] &= ~(1u << (e - 16) % 32);
    enter(e, r[15]);
  }
  if (r[15] == 0x112 && r[0] == 0x101 && romcode == 0x4446) r[0] = 0x120;   // 表の「FD」
  if (r[15] == 0x110) romcode = r[0];
  if (r[15] == 0x112 && r[0] == 0x101) for (int k = 0; k < 6; k++) if (romcode == (romfn[k][0] | romfn[k][1] << 8)) r[0] = 0x131 + k * 2;
  if (r[15] - 0x130u < 12) romflash((r[15] - 0x130) / 2);
  ipc = r[15]; hist[hp++ & 63] = ipc; u16 *p = (u16 *)memp(ipc, 2, 0); if (!p) die("命令を読めない番地", ipc);
  u32 i = *p; int big = i >= 0xe800, run = 1, s = 1; if (big) { u16 *w = (u16 *)memp(ipc + 2, 2, 0); i = i << 16 | *w; }
  npc = ipc + (big ? 4 : 2); u32 it = itstate; if (it & 15) { run = cond(it >> 4); s = 0; }
  u32 sp0 = r[13];
  if (run) { if (big) t32(i); else t16(i, s); }
  if (r[13] < sp0 && r[13] < splim[SPI] && !fault_ex) { r[13] = sp0; cfsr |= 1 << 20; fault_ex = 6; }   // スタックあふれ (STKOF)
  if (it & 15 && itstate == it) itstate = it & 7 ? (it & 0xe0) | (it << 1 & 31) : 0;
  if (fault_ex) {
    int x = fault_ex; fault_ex = 0; if (x != 11 && !(shcsr >> (x == 5 ? 17 : 18) & 1)) die("例外 (HardFault)", x);
    if (exprio(x) >= curprio()) die("この優先度では受けられない例外", x);
    if (x != 11) itstate = it; enter(x, x == 11 ? npc : ipc);
  } else r[15] = npc;
  cyc++;
}
#include "rv32.h"
static void run1(void) {                               // コア 1 を、コア 0 と同じ時刻まで進める
  if (!c1on) return;
  swapcore(); u64 to = cyc; cyc = c1cyc;
  if (c1rv) while (cyc < to && c1on) rvstep();            // コア 1 が RISC-V のとき
  while (cyc < to && c1on) {
    if (sleeping) { tick(); if (!(pend[0] & en[0]) && !(pend[1] & en[1]) && !syspend) { u64 t = to; if (syst_csr & 1 && syst_next < t) t = syst_next; for (int i = 0; i < 4; i++) if (armed1 >> i & 1) { u64 w = (us() + (u32)(alarm1[i] - (u32)us())) * MHZ; if (w < t) t = w; } if (smp) for (int i = 0; i < 4; i++) if (armed >> i & 1) { u64 w = (us() + (u32)(alarm_[i] - (u32)us())) * MHZ; if (w < t) t = w; } cyc = t > cyc ? t : cyc + 1; continue; } sleeping = 0; }
    step();
  }
  c1cyc = cyc > to ? cyc : to; swapcore(); cyc = to;
}
int main(int ac, char **av) {
  flash = malloc(FLASH_SZ); memset(flash, 255, FLASH_SZ); psram = malloc(PSRAM_SZ); sram = malloc(SRAM_SZ); srand(1); for (u32 i = 0; i < PSRAM_SZ; i++) psram[i] = rand();
  for (u32 i = 0; i < SRAM_SZ; i++) sram[i] = rand();   // 電源を入れた直後の RAM は不定
  FILE *f = fopen(av[1], "rb"); if (!f || !fread(flash, 1, FLASH_SZ, f)) return 1; fclose(f);
  double lim = ac > 2 ? atof(av[2]) : 10; if (ac > 3) { static char buf[65536]; f = fopen(av[3], "rb"); if (f) buf[fread(buf, 1, 65535, f)] = 0, fclose(f), in = buf; }
  // ブート ROM: 関数の表を引くと「0 を返すだけの関数」が出る
  u16 z[] = {0x2000, 0x4770, 0xa000 | 0, 0x4770}; memcpy(rom + 0x100, z, 4); u16 g[] = {0x4800, 0x4770}; memcpy(rom + 0x110, g, 4); u32 q = 0x101; memcpy(rom + 0x114, &q, 4);
  APB(0x400e0000) = 0x601b4b01; APB(0x400e0004) = 0xbf004770; APB(0x400e0008) = 0x400e0ffc;   // ブート ROM が RAM に残す、XIP へ戻すプログラム。ldr r3, =0x400e0ffc; str r3, [r3]; bx lr
  for (int i = 0; i < 6; i++) { u16 b = 0x4770; memcpy(rom + 0x130 + i * 2, &b, 2); }
  q = 0x400e0100; memcpy(rom + 0x120, &q, 4);          // フラッシュの情報 (FD) の置き場所
  u16 h = 0x111; memcpy(rom + 0x16, &h, 2); memcpy(rom + 0x18, &h, 2); rom[0x10] = 'M'; rom[0x11] = 'u'; rom[0x12] = 2; rom[0x13] = 2;
  APB(0x40020000) = 0x1fffffff & ~(1u << 6 | 1u << 9); for (int i = 0; i < 48; i++) APB(0x40028004 + i * 8) = 31, APB(0x40038004 + i * 4) = 0x116;
  APB(0x40130000) = 0x9a3c51e7; APB(0x40130004) = 0x5d02b846;               // チップの番号 (見本)
  APB(0x40050004) = APB(0x40058004) = 0x2d; APB(0x40000000) = 0x20004927;  // CHIP_ID
  vtor = 0x10000000; memcpy(&r[13], flash, 4); memcpy(&r[15], flash + 4, 4); r[15] &= ~1u; sp_[0] = r[13]; r[14] = ~0u;   // vector が先頭にある前提
  actlr = 1u << 29; u64 end = lim * MHZ * 1e6;         // EXTEXCLALL が立った状態から始め、消し忘れを見つける
  gpiolog = !!getenv("GPIOLOG"); if (getenv("SMP")) smp = 1, c1boot = 1;   // 電源を入れた直後、コア 1 はブート ROM の中で待っている
  cpacr = 3u << 14;                    // ブート ROM は、RCP (コプロセッサー 7) を使える状態で終わる
  for (u64 next = 0; cyc < end; ) { step(); if (cyc >= next) { run1(); if (usbt <= cyc) usbrun(); hxrun(); next = cyc + 32; if (!(cyc >> 5 & 2047)) piorun(cyc); } }
  piorun(cyc); ledlatch();
  fflush(stdout); fprintf(stderr, "\n[emu] %.1f 秒で終わり", lim); if (blink[0] | blink[1]) fprintf(stderr, "。LED の点灯: GP6 %u 回、GP7 %u 回", blink[0], blink[1]); if (nerase | nprog) fprintf(stderr, "。フラッシュ: 消去 %u ブロック、書き込み %u ページ", nerase, nprog);
  if (nframe) fprintf(stderr, "。カラー LED: %u 回、間隔は最大 %.1f ミリ秒、おかしい信号 %u 回", nframe, (ledgap >> 8) / (MHZ * 1e3), badled);
  if (uenum) fprintf(stderr, "。USB: 接続 %u 回、PC へ %u バイト、PC から %u バイト", uenum, uin, uout), lanin | lanout ? fprintf(stderr, "、LAN: PC へ %u、PC から %u フレーム", lanin, lanout) : 0;
  if (nwof) fprintf(stderr, "。FIFO のあふれ: %u 回", nwof);
  save();
  if (getenv("DUMP")) dump(); return 0;
}
