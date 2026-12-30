// RP2350 (Hazard3 1 コア) の模擬実行。書き込み用イメージ flash-image.bin を、そのまま 0x10000000 から動かす。
//
// 目的は、実機がないときに「ブートローダー → カーネル → シェル」まで動くかを確かめること。
// RP2350 の次の決まりも守る (違反は実機と同じ例外になる):
//   - lr/sc と amo* は内蔵 RAM だけ。ほかの場所の amo* は例外 7、lr は予約が取れず、sc は書くが失敗を返す
//   - PSRAM は、GPIO47 を XIP_CS1 にして、ID を読み、書き込みを許可するまで使えない
//   - UART の文字は、GPIO0 が UART になっていないと出ない
//   - アラインされていない読み書きは例外。mtval はいつも 0
//     (カーネルは起動中に 1 回だけ、わざとずれた番地を読んで試す。mtval が 0 なので、代わりに 0 番地のブート ROM を読む)
// 時間は「1 命令 = 1 クロック + キャッシュの外れの待ち」という粗い見積もり。実機の測定の代わりにはならない。
//
// ビルド: gcc -O3 -march=native -o rp2350emu rp2350emu.c
// 使い方: ./rp2350emu flash-image.bin [入力の台本] [動かす秒数 (模擬の中の時間)]
//   台本は 1 行が 1 つの入力。プロンプト「# 」が出て暇になると、次の行を送る。「@sleep 3」は 3 秒待つ
//   台本を「-」にすると、キーボードから入力する
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>

typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef uint16_t u16; typedef uint8_t u8;

#define CLK_MHZ 150
#define FLASH 0x10000000u
#define FLASH_SZ (16u << 20)
#define PSRAM 0x11000000u
#define PSRAM_SZ (8u << 20)
#define SRAM 0x20000000u
#define SRAM_SZ (520u << 10)

static u8 *flash, *psram, *sram, rom[32 << 10];   // rom は読めるだけ (中身は 0)
static u32 x[32], pc, priv = 3;
static u64 cyc, insns, mtime_off;
static u32 mstatus = 0x1800, mie, mtvec, mscratch, mepc, mcause, mcounteren, mcountinh, pmpcfg[4], pmpaddr[16], pmpcfgm;
static u32 meiea[16], meictx = 1 << 15;
static u32 res_addr; static int res_ok, sc_loop;
static u64 mtimecmp = ~0ull; static u32 mtime_ctrl = 0xd;
static u64 stat_amo_trap, stat_trap[16], stat_irq[3], stat_hit, stat_miss, stat_wfi;
static int stop; static const char *stopwhy = "";

static void say(const char *f, ...) { va_list a; va_start(a, f); fflush(stdout); fprintf(stderr, "\n[emu %.3fs] ", cyc / (CLK_MHZ * 1e6)); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }

// ---- 周辺回路 ----
static u32 apb[0x140000 / 4];                    // 0x40000000〜。XOR/SET/CLR の別名もここで処理する
#define APB(a) apb[((a) - 0x40000000u) >> 2]
static u32 gpio_out, gpio_oe, gpio_in_ext = 0xffffffff; static int gpio_log = 1;
static int psram_ok(void) { return (APB(0x40028004 + 47 * 8) & 31) == 9 && !(APB(0x40038004 + 47 * 4) & 0x180); }
static int psram_id_ok, psram_quad;
static int pin_ok(int p, u32 f) { return (APB(0x40028004 + p * 8) & 31) == f && !(APB(0x40038004 + p * 4) & 0x100); }

static u32 uart_ris, uart_imsc; static u8 rx[4096]; static unsigned rxh, rxt;
static char tail[8]; static int uart_warn;
static FILE *script; static int interactive; static u64 script_wait; static int script_end;
static void tx(u8 c) {
  if (!pin_ok(0, 2)) { if (!uart_warn++) say("UART の文字を捨てた: GPIO0 が UART になっていない"); return; }
  if (!(APB(0x40070030) & 1)) { if (!uart_warn++) say("UART が有効になっていない"); return; }
  putchar(c); if (c == '\n' || interactive) fflush(stdout);
  memmove(tail, tail + 1, 7); tail[7] = c;
}
static u32 uart_mis(void) { u32 r = uart_ris & ~0x50; if (rxh != rxt) r |= 0x50; return r & uart_imsc; }

static u32 qmi_csr; static u8 qmi_rx[64]; static unsigned qh, qt; static int qcmd = -1, qn;
static u8 qmi_xfer(u32 v) {
  if (!(qmi_csr & 8)) return 0xff;               // CS1 が選ばれていない
  u8 b = v, r = 0xff;
  if (!qn++) qcmd = b;
  if (qcmd == 0x9f && psram_ok()) { if (qn == 6) r = 0x5d, psram_id_ok = 1; if (qn == 7) r = 0x46; }
  if (qcmd == 0x35 && psram_ok()) psram_quad = 1;
  return r;
}

static u64 mtime(void) { return cyc / CLK_MHZ + mtime_off; }
static int fault;                                // 1 = バスのエラー

static u32 io_read(u32 a, int sz) {
  if ((a >> 28) == 0xd) {
    u32 o = a & 0xffff;
    switch (o) {
      case 0x000: return 0;
      case 0x004: return (gpio_in_ext & ~gpio_oe) | (gpio_out & gpio_oe);
      case 0x008: return 0;
      case 0x010: return gpio_out;
      case 0x030: return gpio_oe;
      case 0x018: case 0x020: case 0x028: case 0x038: case 0x040: return 0;
      case 0x1a0: return 0;
      case 0x1a4: return mtime_ctrl;
      case 0x1b0: return mtime();
      case 0x1b4: return mtime() >> 32;
      case 0x1b8: return mtimecmp;
      case 0x1bc: return mtimecmp >> 32;
    }
    say("SIO の未対応の読み出し %08x pc=%08x", a, pc); return 0;
  }
  if (a < 0x40000000u || a >= 0x40140000u) { fault = 1; return 0; }
  u32 b = a & ~0x3003u, v;
  if ((b & ~0xfffu) == 0x40070000u) {
    switch (b & 0xfff) {
      case 0x00: { u8 c = 0; if (rxh != rxt) c = rx[rxt++ % sizeof rx]; return c; }
      case 0x18: return 0x80 | (rxh == rxt ? 0x10 : 0);
      case 0x38: return uart_imsc;
      case 0x3c: return uart_ris | (rxh != rxt ? 0x50 : 0);
      case 0x40: return uart_mis();
      case 0xfe0: return 0x11; case 0xfe4: return 0x10; case 0xfe8: return 0x34; case 0xfec: return 0;
      case 0xff0: return 0x0d; case 0xff4: return 0xf0; case 0xff8: return 0x05; case 0xffc: return 0xb1;
    }
  }
  switch (b) {
    case 0x40020008: v = ~APB(0x40020000); break;             // RESET_DONE
    case 0x40048004: v = APB(0x40048000) >> 12 == 0xfab ? 0x80001000 : 0; break;
    case 0x40050000: case 0x40058000: v = APB(b) | ((APB(b + 4) & 0x21) == 0 ? 1u << 31 : 0); break;
    case 0x400d0000: v = (qmi_csr & ~2u) | 1 << 11 | (qh == qt ? 1 << 16 : 0); break;
    case 0x400d0008: v = qh != qt ? qmi_rx[qt++ % 64] : 0; break;
    default: v = APB(b);
  }
  return v >> (sz < 4 ? (a & 3) * 8 : 0);
}

static void gpio_changed(u32 old) {
  u32 d = (old ^ gpio_out) & gpio_oe & 0xc0;
  static int n; if (!d || !gpio_log) return;
  for (int p = 6; p <= 7; p++) if (d >> p & 1 && n < 60) { n++; say("GP%d の LED が%s%s", p, gpio_out >> p & 1 ? "ついた" : "消えた", pin_ok(p, 5) ? "" : " (ただしピンの設定がまだ)"); }
}

static void io_write(u32 a, u32 v, int sz) {
  if ((a >> 28) == 0xd) {
    u32 o = a & 0xffff, old = gpio_out;
    if (priv != 3) return;                       // ユーザーモードは Non-secure の側。割り当てがないピンは動かない
    switch (o) {
      case 0x010: gpio_out = v; gpio_changed(old); return;
      case 0x018: gpio_out |= v; gpio_changed(old); return;
      case 0x020: gpio_out &= ~v; gpio_changed(old); return;
      case 0x028: gpio_out ^= v; gpio_changed(old); return;
      case 0x030: gpio_oe = v; return;
      case 0x038: gpio_oe |= v; return;
      case 0x040: gpio_oe &= ~v; return;
      case 0x1a0: return;
      case 0x1a4: mtime_ctrl = v & 15; return;
      case 0x1b0: case 0x1b4: say("mtime への書き込みは未対応"); return;
      case 0x1b8: mtimecmp = (mtimecmp & ~0xffffffffull) | v; return;
      case 0x1bc: mtimecmp = (mtimecmp & 0xffffffff) | (u64)v << 32; return;
    }
    say("SIO の未対応の書き込み %08x = %08x pc=%08x", a, v, pc); return;
  }
  if (a < 0x40000000u || a >= 0x40140000u) { fault = 1; return; }
  if (sz == 1) v = (v & 255) * 0x01010101u; else if (sz == 2) v = (v & 0xffff) * 0x10001u;   // APB は 32 ビット幅へ複製する
  u32 b = a & ~0x3003u, op = a >> 12 & 3;
  if ((b & ~0xfffu) == 0x40070000u && (b & 0xfff) != 0x24 && (b & 0xfff) != 0x28 && (b & 0xfff) != 0x2c && (b & 0xfff) != 0x30) {
    switch (b & 0xfff) {
      case 0x00: tx(v); uart_ris |= 0x20; return;
      case 0x38: uart_imsc = v; return;
      case 0x44: uart_ris &= ~v; return;
    }
  }
  if (b == 0x400d0000) {
    u32 n = op == 1 ? qmi_csr ^ v : op == 2 ? qmi_csr | v : op == 3 ? qmi_csr & ~v : v;
    if ((qmi_csr ^ n) & 8) qn = 0, qcmd = -1;
    qmi_csr = n; return;
  }
  if (b == 0x400d0004) { qmi_rx[qh++ % 64] = qmi_xfer(v); return; }
  u32 *r = &APB(b);
  *r = op == 1 ? *r ^ v : op == 2 ? *r | v : op == 3 ? *r & ~v : v;
}

// ---- XIP キャッシュ (16 KB、2 ウェイ、1 行 8 バイト)。待ち時間の見積もりだけに使う ----
static u32 tag[1024][2]; static u8 lru[1024], dirty[1024][2];
#define MISS_COST 72                             // 8 バイトを 4 本線・75 MHz で読む間のクロック数 (コマンド、番地、待ち、データ、選択の切り替え)
static inline void cache(u32 a, int wr) {
  u32 l = a >> 3, s = l & 1023, t = l | 0x80000000u;
  int w = tag[s][0] == t ? 0 : tag[s][1] == t ? 1 : -1;
  if (w >= 0) stat_hit++;
  else { stat_miss++; w = lru[s]; cyc += MISS_COST + (dirty[s][w] ? 45 : 0); tag[s][w] = t; dirty[s][w] = 0; }
  lru[s] = !w; if (wr) dirty[s][w] = 1;
}

static inline u8 *mem(u32 a, int sz, int wr) {
  if (a - PSRAM < PSRAM_SZ) {
    if (!psram_id_ok || !psram_quad) { fault = 1; return 0; }
    if (wr && !(APB(0x400c8000) >> 11 & 1)) { fault = 1; return 0; }
    cache(a, wr); return psram + (a - PSRAM);
  }
  if (a - SRAM < SRAM_SZ) return sram + (a - SRAM);
  if (a < sizeof rom) { if (wr) { fault = 1; return 0; } return rom + a; }
  if (a - FLASH < FLASH_SZ) { if (wr) { fault = 1; return 0; } cache(a, 0); return flash + (a - FLASH); }
  return 0;
}

static void trap(u32 cause, u32 epc) {
  if (cause < 16) stat_trap[cause]++;
  mepc = epc; mcause = cause;
  mstatus = (mstatus & ~0x1880u) | (mstatus >> 3 & 1) << 7 | priv << 11; mstatus &= ~8u;
  priv = 3; pc = mtvec & ~3u;
  if (cause != 0x8000000b) meictx &= ~1u; else if (mtvec & 1) pc += 44;
  if (cause == 0x80000007 && mtvec & 1) pc += 28;
}

static int next_irq(u32 minpri) {                // 優先度はすべて 0
  if (minpri > 0) return -1;
  if (uart_mis() && meiea[33 / 32] >> 33 % 32 & 1) return 33;
  return -1;
}
static u32 mip(void) { u32 r = 0; if (mtime() >= mtimecmp) r |= 1 << 7; if (next_irq(meictx >> 16 & 31) >= 0) r |= 1 << 11; return r; }

static int csr(u32 n, u32 *old, int wr, u32 v, int op) {   // op: 1=書く 2=立てる 3=消す
  u32 o;
#define RW(r, m) o = r; if (wr) r = ((op == 1 ? v : op == 2 ? r | v : r & ~v) & (m)) | (r & ~(u32)(m)); break
  if ((n >> 8 & 3) > priv) return 0;
  switch (n) {
    case 0x300: RW(mstatus, 0x221888);
    case 0x301: o = 0x40901107; break;           // RV32IMABCUX
    case 0x304: RW(mie, 0x888);
    case 0x305: RW(mtvec, 0xfffffffd);
    case 0x306: RW(mcounteren, 7);
    case 0x310: case 0x30a: case 0x31a: o = 0; break;
    case 0x320: RW(mcountinh, 5);
    case 0x340: RW(mscratch, ~0u);
    case 0x341: RW(mepc, ~1u);
    case 0x342: RW(mcause, 0x8000000f);
    case 0x343: o = 0; break;
    case 0x344: o = mip(); break;
    case 0x3a0: case 0x3a1: RW(pmpcfg[n & 3], 0x9f9f9f9f);
    case 0x3a2: o = 0x001f1f1f; break; case 0x3a3: o = 0; break;
    case 0x3b0 ... 0x3b7: RW(pmpaddr[n & 15], 0x3fffffff);
    case 0x3b8 ... 0x3bf: o = 0; break;
    case 0xbd0: RW(pmpcfgm, 0xffff);
    case 0xb00: case 0xc00: o = cyc; break; case 0xb80: case 0xc80: o = cyc >> 32; break;
    case 0xb02: case 0xc02: o = insns; break; case 0xb82: case 0xc82: o = insns >> 32; break;
    case 0xb03 ... 0xb1f: case 0xb83 ... 0xb9f: case 0x323 ... 0x33f: o = 0; break;
    case 0xbe0: { u32 i = v & 31, w = v >> 16; if (i > 15) i = 15; int k = i / 2, s = (i & 1) * 16; o = (meiea[k] >> s & 0xffff) << 16;
        if (wr) { u32 m = w << s; meiea[k] = op == 1 ? (meiea[k] & ~(0xffffu << s)) | m : op == 2 ? meiea[k] | m : meiea[k] & ~m; } break; }
    case 0xbe4: { int q = next_irq(meictx >> 24 & 15); o = q < 0 ? 1u << 31 : (u32)q << 2;
        if (wr && op != 3 && v & 1) { meictx &= ~0x1fbff0u & ~(1u << 15); if (q < 0) meictx |= 1u << 15 | 0x10u << 16; else meictx |= (u32)q << 4 | 1u << 16; } break; }
    case 0xbe5: { o = meictx & ~0xeu; int clr = wr && op != 3 && v & 2; if (clr) o |= (mie >> 7 & 1) << 3 | (mie >> 3 & 1) << 2;
        if (wr) { u32 nv = op == 1 ? v : op == 2 ? meictx | v : meictx & ~v; meictx = nv & 0xff1f9ff1u;
          if (op != 3) { if (v & 8) mie |= 0x80; if (v & 4) mie |= 8; } if (clr) mie &= ~0x88u; } break; }
    case 0xbf0: o = 0; break;
    case 0xf11: o = 0x493 * 2; break; case 0xf12: o = 0x1b; break; case 0xf13: o = 0x86fc4e3f; break; case 0xf14: case 0xf15: o = 0; break;
    default: return 0;
  }
  *old = o; return 1;
}

// ---- 16 ビット命令を 32 ビットに広げる ----
static u32 rvc[65536];
#define R(o, f3, f7, d, a, b) ((u32)(f7) << 25 | (u32)(b) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)(d) << 7 | (o))
#define I(o, f3, d, a, i) ((u32)((i) & 0xfff) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)(d) << 7 | (o))
#define S(o, f3, a, b, i) ((u32)((i) >> 5 & 127) << 25 | (u32)(b) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)((i) & 31) << 7 | (o))
static u32 J(int d, s32 i) { return (u32)(i >> 20 & 1) << 31 | (i >> 1 & 1023) << 21 | (i >> 11 & 1) << 20 | (i >> 12 & 255) << 12 | d << 7 | 0x6f; }
static u32 B(int f3, int a, int b, s32 i) { return (u32)(i >> 12 & 1) << 31 | (i >> 5 & 63) << 25 | b << 20 | a << 15 | f3 << 12 | (i >> 1 & 15) << 8 | (i >> 11 & 1) << 7 | 0x63; }
static u32 expand(u32 c) {
#define b(h, l) (c >> (l) & ((1u << ((h) - (l) + 1)) - 1))
  int q = c & 3, f = c >> 13, rd = b(11, 7), r2 = b(6, 2), d_ = b(4, 2) + 8, s_ = b(9, 7) + 8;
  s32 im6 = (s32)((b(12, 12) << 5 | b(6, 2)) << 26) >> 26;
  if (!c) return 0;
  if (q == 0) {
    u32 lw = b(12, 10) << 3 | b(6, 6) << 2 | b(5, 5) << 6;
    if (f == 0) { u32 n = b(12, 11) << 4 | b(10, 7) << 6 | b(6, 6) << 2 | b(5, 5) << 3; return n ? I(0x13, 0, d_, 2, n) : 0; }
    if (f == 2) return I(3, 2, d_, s_, lw);
    if (f == 6) return S(0x23, 2, s_, d_, lw);
    if (f == 4) { u32 k = b(12, 10), bu = b(5, 5) << 1 | b(6, 6), h = b(5, 5) << 1;   // Zcb
      if (k == 0) return I(3, 4, d_, s_, bu); if (k == 1) return I(3, b(6, 6) ? 1 : 5, d_, s_, h);
      if (k == 2) return S(0x23, 0, s_, d_, bu); if (k == 3 && !b(6, 6)) return S(0x23, 1, s_, d_, h); }
    return 0;
  }
  if (q == 1) {
    s32 j = (s32)((b(12, 12) << 11 | b(11, 11) << 4 | b(10, 9) << 8 | b(8, 8) << 10 | b(7, 7) << 6 | b(6, 6) << 7 | b(5, 3) << 1 | b(2, 2) << 5) << 20) >> 20;
    s32 bi = (s32)((b(12, 12) << 8 | b(11, 10) << 3 | b(6, 5) << 6 | b(4, 3) << 1 | b(2, 2) << 5) << 23) >> 23;
    switch (f) {
      case 0: return I(0x13, 0, rd, rd, im6);
      case 1: return J(1, j);
      case 2: return I(0x13, 0, rd, 0, im6);
      case 3: if (rd == 2) { s32 n = (s32)((b(12, 12) << 9 | b(6, 6) << 4 | b(5, 5) << 6 | b(4, 3) << 7 | b(2, 2) << 5) << 22) >> 22; return n ? I(0x13, 0, 2, 2, n) : 0; }
              return im6 ? (u32)im6 << 12 | rd << 7 | 0x37 : 0;
      case 4: switch (b(11, 10)) {
          case 0: return b(12, 12) ? 0 : R(0x13, 5, 0, s_, s_, r2);
          case 1: return b(12, 12) ? 0 : R(0x13, 5, 32, s_, s_, r2);
          case 2: return I(0x13, 7, s_, s_, im6);
          default: if (!b(12, 12)) { static const int F3[] = {0, 4, 6, 7}; return R(0x33, F3[b(6, 5)], b(6, 5) ? 0 : 32, s_, s_, d_); }
            if (b(6, 5) == 2) return R(0x33, 0, 1, s_, s_, d_);
            if (b(6, 5) == 3) switch (b(4, 2)) { case 0: return I(0x13, 7, s_, s_, 255); case 1: return I(0x13, 1, s_, s_, 0x604); case 2: return R(0x33, 4, 4, s_, s_, 0); case 3: return I(0x13, 1, s_, s_, 0x605); case 5: return I(0x13, 4, s_, s_, -1); }
            return 0; }
      case 5: return J(0, j);
      case 6: return B(0, s_, 0, bi);
      default: return B(1, s_, 0, bi);
    }
  }
  switch (f) {
    case 0: return b(12, 12) ? 0 : R(0x13, 1, 0, rd, rd, r2);
    case 2: return rd ? I(3, 2, rd, 2, b(12, 12) << 5 | b(6, 4) << 2 | b(3, 2) << 6) : 0;
    case 4: if (!b(12, 12)) return r2 ? R(0x33, 0, 0, rd, 0, r2) : rd ? I(0x67, 0, 0, rd, 0) : 0;
            return r2 ? R(0x33, 0, 0, rd, rd, r2) : rd ? I(0x67, 0, 1, rd, 0) : 0x00100073;
    case 6: return S(0x23, 2, 2, r2, b(12, 9) << 2 | b(8, 7) << 6);
  }
  return 0;
#undef b
}

static void feed(void) {                         // 暇になったときに入力を進める
  if (interactive) { u8 c; if (rxh == rxt && read(0, &c, 1) == 1) { if (c == 1) stop = 1; else rx[rxh++ % sizeof rx] = c; } return; }
  if (!script || rxh != rxt || memcmp(tail + 6, "# ", 2) || cyc < script_wait) return;
  char l[512]; if (!fgets(l, sizeof l, script)) { if (!script_end) { script_end = 1; stop = 1; stopwhy = "台本の終わり"; } return; }
  l[strcspn(l, "\r\n")] = 0;
  if (!strncmp(l, "@sleep ", 7)) { script_wait = cyc + (u64)(atof(l + 7) * CLK_MHZ * 1e6); return; }
  if (!strncmp(l, "@press ", 7)) { gpio_in_ext &= ~(1u << atoi(l + 7)); return; }
  if (!strncmp(l, "@release ", 9)) { gpio_in_ext |= 1u << atoi(l + 9); return; }
  for (char *p = l; *p; p++) rx[rxh++ % sizeof rx] = *p; rx[rxh++ % sizeof rx] = '\r'; tail[7] = 0;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "使い方: %s flash-image.bin [台本 | -] [秒数]\n", argv[0]); return 2; }
  flash = malloc(FLASH_SZ); psram = calloc(1, PSRAM_SZ); sram = calloc(1, SRAM_SZ); memset(flash, 0xff, FLASH_SZ);
  srand(1); for (u32 i = 0; i < PSRAM_SZ; i++) psram[i] = rand();   // 電源を入れた直後の RAM は不定
  for (u32 i = 0; i < SRAM_SZ; i++) sram[i] = rand();
  FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; } size_t n = fread(flash, 1, FLASH_SZ, f); fclose(f);
  static struct termios t0; if (argc > 2) { if (!strcmp(argv[2], "-")) { interactive = 1; fcntl(0, F_SETFL, O_NONBLOCK); if (isatty(0)) { tcgetattr(0, &t0); struct termios t = t0; cfmakeraw(&t); t.c_oflag |= OPOST | ONLCR; tcsetattr(0, TCSANOW, &t); } }
    else if (!(script = fopen(argv[2], "r"))) { perror(argv[2]); return 2; } }
  u64 limit = (u64)((argc > 3 ? atof(argv[3]) : 60) * CLK_MHZ * 1e6);
  for (u32 i = 0; i < 65536; i++) rvc[i] = expand(i);
  APB(0x40020000) = 0x1fffffff & ~(1u << 6 | 1u << 7 | 1u << 9 | 1u << 10); // リセット中。ブート ROM が使う IO と PADS は解除済み
  for (int i = 0; i < 48; i++) APB(0x40028004 + i * 8) = 31, APB(0x40038004 + i * 4) = 0x116;
  APB(0x40050004) = APB(0x40058004) = 0x2d;
  // ブート ROM の代わり: 先頭 4 KB に、RISC-V の実行イメージの印があるか
  int ok = 0; for (u32 a = 0; a + 20 <= 4096; a += 4) { u32 *w = (u32 *)(flash + a); if (w[0] == 0xffffded3) { ok = (w[1] & 0xff) == 0x42 && (w[1] >> 16) == 0x1101 && w[4] == 0xab123579; break; } }
  if (!ok) { fprintf(stderr, "RP2350 の RISC-V の実行イメージではない\n"); return 1; }
  fprintf(stderr, "[emu] %zu バイトを読み込み、0x10000000 から実行\n", n);
  pc = FLASH;

  u32 poll = 0;
  while (!stop) {
    if (!(++poll & 255)) {
      if (cyc > limit) { stopwhy = "時間切れ"; break; }
      if (!(poll & 0xfffff)) feed();
      if (mstatus & 8 || priv != 3) {
        u32 p = mip() & mie;
        if (p & 0x800) { int q = next_irq(0); stat_irq[0]++; meictx = (meictx & 0x0000fff0u) | (meictx >> 24 & 15) << 28 | (meictx >> 16 & 15) << 24 | 1u << 16 | 1; (void)q; trap(0x8000000b, pc); }
        else if (p & 0x80) { stat_irq[1]++; trap(0x80000007, pc); }
      }
    }
    u32 ip = pc, op, len = 4;
    if (ip & 1) { trap(0, ip); continue; }
    fault = 0; u8 *q = mem(ip, 2, 0);
    if (!q) { static int k; if (k++ < 5) say("命令を読めない pc=%08x ra=%08x", ip, x[1]); trap(1, ip); if (stat_trap[1] > 1000) { stopwhy = "暴走"; break; } continue; }
    op = *(u16 *)q;
    if ((op & 3) != 3) { op = rvc[op]; len = 2; }
    else { if ((ip & 7) == 6) { q = mem(ip + 2, 2, 0); if (!q) { trap(1, ip); continue; } op |= (u32)*(u16 *)q << 16; } else op |= (u32)*(u16 *)(q + 2) << 16; }
    pc = ip + len; cyc++; insns++;
    u32 rd = op >> 7 & 31, f3 = op >> 12 & 7, a = x[op >> 15 & 31], b = x[op >> 20 & 31], v = 0; s32 im = (s32)op >> 20;
    switch (op & 127) {
      case 0x37: v = op & 0xfffff000; break;
      case 0x17: v = ip + (op & 0xfffff000); break;
      case 0x6f: { v = pc; s32 j = (s32)(op & 0x80000000) >> 11 | (op & 0xff000) | (op >> 9 & 0x800) | (op >> 20 & 0x7fe); pc = ip + j; cyc++; break; }
      case 0x67: v = pc; pc = (a + im) & ~1u; cyc++; break;
      case 0x63: { int t; switch (f3) { case 0: t = a == b; break; case 1: t = a != b; break; case 4: t = (s32)a < (s32)b; break; case 5: t = (s32)a >= (s32)b; break; case 6: t = a < b; break; case 7: t = a >= b; break; default: goto ill; }
        if (t) { s32 j = (s32)(op & 0x80000000) >> 19 | (op << 4 & 0x800) | (op >> 20 & 0x7e0) | (op >> 7 & 0x1e); pc = ip + j; cyc++; } continue; }
      case 0x03: { u32 ad = a + im; int sz = 1 << (f3 & 3); if (f3 == 3 || f3 > 5) goto ill; if (ad & (sz - 1)) { trap(4, ip); continue; }
        u8 *m = mem(ad, sz, 0); u32 w = m ? (sz == 1 ? *m : sz == 2 ? *(u16 *)m : *(u32 *)m) : fault ? 0 : io_read(ad, sz);
        if (fault) { trap(5, ip); continue; }
        v = f3 == 0 ? (u32)(s32)(int8_t)w : f3 == 1 ? (u32)(s32)(int16_t)w : f3 == 4 ? (w & 255) : f3 == 5 ? (w & 0xffff) : w; break; }
      case 0x23: { u32 ad = a + ((s32)(op & 0xfe000000) >> 20 | rd); int sz = 1 << f3; if (f3 > 2) goto ill; if (ad & (sz - 1)) { trap(6, ip); continue; }
        u8 *m = mem(ad, sz, 1); if (m) { if (sz == 1) *m = b; else if (sz == 2) *(u16 *)m = b; else *(u32 *)m = b; } else if (!fault) io_write(ad, b, sz);
        if (fault) trap(7, ip); continue; }
      case 0x13: { u32 sh = op >> 20 & 31, f7 = op >> 25;
        switch (f3) {
          case 0: v = a + im; break; case 2: v = (s32)a < im; break; case 3: v = a < (u32)im; break; case 4: v = a ^ im; break; case 6: v = a | im; break; case 7: v = a & im; break;
          case 1: if (f7 == 0) v = a << sh; else if (f7 == 0x14) v = a | 1u << sh; else if (f7 == 0x24) v = a & ~(1u << sh); else if (f7 == 0x34) v = a ^ 1u << sh;
            else if (f7 == 0x30) { if (sh == 0) v = a ? __builtin_clz(a) : 32; else if (sh == 1) v = a ? __builtin_ctz(a) : 32; else if (sh == 2) v = __builtin_popcount(a); else if (sh == 4) v = (s32)(int8_t)a; else if (sh == 5) v = (s32)(int16_t)a; else goto ill; } else goto ill; break;
          case 5: if (f7 == 0) v = a >> sh; else if (f7 == 32) v = (s32)a >> sh; else if (f7 == 0x30) v = a >> sh | a << (-sh & 31); else if (f7 == 0x24) v = a >> sh & 1;
            else if (op >> 20 == 0x698) v = __builtin_bswap32(a); else if (op >> 20 == 0x287) { for (int i = 0; i < 4; i++) if (a >> i * 8 & 255) v |= 255u << i * 8; } else goto ill; break;
        } break; }
      case 0x33: { u32 f7 = op >> 25, sh = b & 31;
        switch (f7 << 3 | f3) {
          case 0: v = a + b; break; case 1: v = a << sh; break; case 2: v = (s32)a < (s32)b; break; case 3: v = a < b; break; case 4: v = a ^ b; break; case 5: v = a >> sh; break; case 6: v = a | b; break; case 7: v = a & b; break;
          case 8: v = a * b; break; case 9: v = ((int64_t)(s32)a * (s32)b) >> 32; break; case 10: v = ((int64_t)(s32)a * (int64_t)(u64)b) >> 32; break; case 11: v = ((u64)a * b) >> 32; break;
          case 12: cyc += 17; v = !b ? ~0u : a == 0x80000000 && b == ~0u ? a : (u32)((s32)a / (s32)b); break; case 13: cyc += 17; v = b ? a / b : ~0u; break;
          case 14: cyc += 17; v = !b ? a : a == 0x80000000 && b == ~0u ? 0 : (u32)((s32)a % (s32)b); break; case 15: cyc += 17; v = b ? a % b : a; break;
          case 256: v = a - b; break; case 261: v = (s32)a >> sh; break;
          case 0x10 << 3 | 2: v = b + (a << 1); break; case 0x10 << 3 | 4: v = b + (a << 2); break; case 0x10 << 3 | 6: v = b + (a << 3); break;
          case 0x20 << 3 | 7: v = a & ~b; break; case 0x20 << 3 | 6: v = a | ~b; break; case 0x20 << 3 | 4: v = ~(a ^ b); break;
          case 5 << 3 | 4: v = (s32)a < (s32)b ? a : b; break; case 5 << 3 | 5: v = a < b ? a : b; break; case 5 << 3 | 6: v = (s32)a > (s32)b ? a : b; break; case 5 << 3 | 7: v = a > b ? a : b; break;
          case 0x30 << 3 | 1: v = a << sh | a >> (-sh & 31); break; case 0x30 << 3 | 5: v = a >> sh | a << (-sh & 31); break;
          case 0x14 << 3 | 1: v = a | 1u << sh; break; case 0x24 << 3 | 1: v = a & ~(1u << sh); break; case 0x34 << 3 | 1: v = a ^ 1u << sh; break; case 0x24 << 3 | 5: v = a >> sh & 1; break;
          case 4 << 3 | 4: v = (a & 0xffff) | b << 16; break; case 4 << 3 | 7: v = (a & 255) | (b & 255) << 8; break;
          default: goto ill;
        } break; }
      case 0x0f: continue;                       // fence、fence.i
      case 0x2f: { u32 f5 = op >> 27; if (f3 != 2) goto ill; int in = a - SRAM < SRAM_SZ; if (a & 3) { trap(f5 == 2 ? 4 : 6, ip); continue; }
        if (!in && f5 != 2 && f5 != 3) { stat_amo_trap++; trap(7, ip); continue; }
        u8 *m = mem(a, 4, f5 != 2); if (!m) { trap(f5 == 2 ? 5 : 7, ip); continue; } u32 *p = (u32 *)m, o = *p;
        switch (f5) {
          case 2: v = o; res_addr = a & ~15u; res_ok = in; break;
          case 3: if (in) { if (res_ok && res_addr == (a & ~15u)) { *p = b; v = 0; } else v = 1; } else { *p = b; v = 1; if (++sc_loop == 100000) { say("内蔵 RAM の外で sc.w が失敗し続けている pc=%08x", ip); } } res_ok = 0; break;
          case 0: *p = o + b; v = o; break; case 1: *p = b; v = o; break; case 4: *p = o ^ b; v = o; break; case 8: *p = o | b; v = o; break; case 12: *p = o & b; v = o; break;
          case 16: *p = (s32)o < (s32)b ? o : b; v = o; break; case 20: *p = (s32)o > (s32)b ? o : b; v = o; break; case 24: *p = o < b ? o : b; v = o; break; case 28: *p = o > b ? o : b; v = o; break;
          default: goto ill; }
        break; }
      case 0x73:
        if (f3 == 0) {
          if (op == 0x73) { trap(priv ? 11 : 8, ip); continue; }
          if (op == 0x00100073) { trap(3, ip); continue; }
          if (op == 0x30200073 && priv == 3) { pc = mepc; priv = mstatus >> 11 & 3; mstatus = (mstatus & ~8u) | (mstatus >> 7 & 1) << 3 | 0x80; mstatus &= ~0x1800u;
            if (meictx & 1) meictx = (meictx & 0x0000fff0u) | (meictx >> 28) << 24 | (meictx >> 24 & 15) << 16;
            poll |= 255; continue; }
          if (op == 0x10500073) {                // wfi: 次の割り込みまで時間を進める
            stat_wfi++; feed();
            if (!(mip() & mie)) { u64 now = mtime(), to = now + 1000; if (mtimecmp > now && mtimecmp < to) to = mtimecmp; cyc += (to - now) * CLK_MHZ; if (interactive) usleep(to - now); if (!(mip() & mie)) pc = ip; }
            poll |= 255; continue; }
          goto ill;
        } else { u32 src = f3 & 4 ? op >> 15 & 31 : a; int k = f3 & 3, wr = k == 1 || (op >> 15 & 31); if (k == 0) goto ill; if (!csr(op >> 20, &v, wr, src, k)) goto ill; poll |= 255; }
        break;
      default: ill: { static int k; if (k++ < 8) say("不正な命令 %08x pc=%08x priv=%u", op, ip, priv); trap(2, ip); continue; }
    }
    if (rd) x[rd] = v;
  }
  fflush(stdout); if (interactive && isatty(0)) tcsetattr(0, TCSANOW, &t0);
  fprintf(stderr, "\n[emu] 終了 (%s): %.2f 秒 (見積もり)、%llu 命令、pc=%08x\n", stopwhy, cyc / (CLK_MHZ * 1e6), (unsigned long long)insns, pc);
  fprintf(stderr, "[emu] キャッシュの外れ %.2f%%、割り込み UART %llu / タイマー %llu、PSRAM への amo の例外 %llu、システムコール %llu\n", 100.0 * stat_miss / (stat_hit + stat_miss + 1),
    (unsigned long long)stat_irq[0], (unsigned long long)stat_irq[1], (unsigned long long)stat_amo_trap, (unsigned long long)stat_trap[8]);
  fprintf(stderr, "[emu] 例外:"); for (int i = 0; i < 16; i++) if (stat_trap[i]) fprintf(stderr, " %d=%llu", i, (unsigned long long)stat_trap[i]); fputc('\n', stderr);
  return 0;
}
