// RISC-V のコア（Hazard3）のまね。コア 1 を RISC-V に切り替えたときに、m33emu.c から使う
// 1 命令を 1 クロックと数える（Arm 側と同じ）。命令の部分は、linux/emu/rp2350emu.c と同じ。割り込みと例外はまねしていないので、起きたら止まる
static u32 rvx[32], rvpc, rvtvec; static int rvres;
#undef N
#undef Z
#undef C
#undef V
static u32 rvc[65536];
#define RV_R(o, f3, f7, d, a, b) ((u32)(f7) << 25 | (u32)(b) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)(d) << 7 | (o))
#define RV_I(o, f3, d, a, i) ((u32)((i) & 0xfff) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)(d) << 7 | (o))
#define RV_S(o, f3, a, b, i) ((u32)((i) >> 5 & 127) << 25 | (u32)(b) << 20 | (u32)(a) << 15 | (f3) << 12 | (u32)((i) & 31) << 7 | (o))
static u32 rv_J(int d, s32 i) { return (u32)(i >> 20 & 1) << 31 | (i >> 1 & 1023) << 21 | (i >> 11 & 1) << 20 | (i >> 12 & 255) << 12 | d << 7 | 0x6f; }
static u32 rv_B(int f3, int a, int b, s32 i) { return (u32)(i >> 12 & 1) << 31 | (i >> 5 & 63) << 25 | b << 20 | a << 15 | f3 << 12 | (i >> 1 & 15) << 8 | (i >> 11 & 1) << 7 | 0x63; }
static u32 rv_expand(u32 c) {
#define b(h, l) (c >> (l) & ((1u << ((h) - (l) + 1)) - 1))
  int q = c & 3, f = c >> 13, rd = b(11, 7), r2 = b(6, 2), d_ = b(4, 2) + 8, s_ = b(9, 7) + 8;
  s32 im6 = (s32)((b(12, 12) << 5 | b(6, 2)) << 26) >> 26;
  if (!c) return 0;
  if (q == 0) {
    u32 lw = b(12, 10) << 3 | b(6, 6) << 2 | b(5, 5) << 6;
    if (f == 0) { u32 n = b(12, 11) << 4 | b(10, 7) << 6 | b(6, 6) << 2 | b(5, 5) << 3; return n ? RV_I(0x13, 0, d_, 2, n) : 0; }
    if (f == 2) return RV_I(3, 2, d_, s_, lw);
    if (f == 6) return RV_S(0x23, 2, s_, d_, lw);
    if (f == 4) { u32 k = b(12, 10), bu = b(5, 5) << 1 | b(6, 6), h = b(5, 5) << 1;   // Zcb
      if (k == 0) return RV_I(3, 4, d_, s_, bu); if (k == 1) return RV_I(3, b(6, 6) ? 1 : 5, d_, s_, h);
      if (k == 2) return RV_S(0x23, 0, s_, d_, bu); if (k == 3 && !b(6, 6)) return RV_S(0x23, 1, s_, d_, h); }
    return 0;
  }
  if (q == 1) {
    s32 j = (s32)((b(12, 12) << 11 | b(11, 11) << 4 | b(10, 9) << 8 | b(8, 8) << 10 | b(7, 7) << 6 | b(6, 6) << 7 | b(5, 3) << 1 | b(2, 2) << 5) << 20) >> 20;
    s32 bi = (s32)((b(12, 12) << 8 | b(11, 10) << 3 | b(6, 5) << 6 | b(4, 3) << 1 | b(2, 2) << 5) << 23) >> 23;
    switch (f) {
      case 0: return RV_I(0x13, 0, rd, rd, im6);
      case 1: return rv_J(1, j);
      case 2: return RV_I(0x13, 0, rd, 0, im6);
      case 3: if (rd == 2) { s32 n = (s32)((b(12, 12) << 9 | b(6, 6) << 4 | b(5, 5) << 6 | b(4, 3) << 7 | b(2, 2) << 5) << 22) >> 22; return n ? RV_I(0x13, 0, 2, 2, n) : 0; }
              return im6 ? (u32)im6 << 12 | rd << 7 | 0x37 : 0;
      case 4: switch (b(11, 10)) {
          case 0: return b(12, 12) ? 0 : RV_R(0x13, 5, 0, s_, s_, r2);
          case 1: return b(12, 12) ? 0 : RV_R(0x13, 5, 32, s_, s_, r2);
          case 2: return RV_I(0x13, 7, s_, s_, im6);
          default: if (!b(12, 12)) { static const int F3[] = {0, 4, 6, 7}; return RV_R(0x33, F3[b(6, 5)], b(6, 5) ? 0 : 32, s_, s_, d_); }
            if (b(6, 5) == 2) return RV_R(0x33, 0, 1, s_, s_, d_);
            if (b(6, 5) == 3) switch (b(4, 2)) { case 0: return RV_I(0x13, 7, s_, s_, 255); case 1: return RV_I(0x13, 1, s_, s_, 0x604); case 2: return RV_R(0x33, 4, 4, s_, s_, 0); case 3: return RV_I(0x13, 1, s_, s_, 0x605); case 5: return RV_I(0x13, 4, s_, s_, -1); }
            return 0; }
      case 5: return rv_J(0, j);
      case 6: return rv_B(0, s_, 0, bi);
      default: return rv_B(1, s_, 0, bi);
    }
  }
  switch (f) {
    case 0: return b(12, 12) ? 0 : RV_R(0x13, 1, 0, rd, rd, r2);
    case 2: return rd ? RV_I(3, 2, rd, 2, b(12, 12) << 5 | b(6, 4) << 2 | b(3, 2) << 6) : 0;
    case 4: if (!b(12, 12)) return r2 ? RV_R(0x33, 0, 0, rd, 0, r2) : rd ? RV_I(0x67, 0, 0, rd, 0) : 0;
            return r2 ? RV_R(0x33, 0, 0, rd, rd, r2) : rd ? RV_I(0x67, 0, 1, rd, 0) : 0x00100073;
    case 6: return RV_S(0x23, 2, 2, r2, b(12, 9) << 2 | b(8, 7) << 6);
  }
  return 0;
#undef b
}
static void rvinit(u32 vec, u32 sp, u32 entry) { if (!rvc[1]) for (u32 i = 0; i < 65536; i++) rvc[i] = rv_expand(i); memset(rvx, 0, sizeof rvx); rvtvec = vec; rvx[2] = sp; rvpc = entry; }
static void rvstep(void) {
  u32 ip = rvpc, op, len = 4; u16 *q = (u16 *)memp(ip, 2, 0); if (!q || ip & 1) goto ill0;
  op = q[0]; if ((op & 3) != 3) op = rvc[op], len = 2; else op |= (u32)q[1] << 16;
  rvpc = ip + len; cyc++;
  u32 rd_ = op >> 7 & 31, f3 = op >> 12 & 7, a = rvx[op >> 15 & 31], b = rvx[op >> 20 & 31], v = 0; s32 im = (s32)op >> 20;
    switch (op & 127) {
      case 0x37: v = op & 0xfffff000; break;
      case 0x17: v = ip + (op & 0xfffff000); break;
      case 0x6f: { v = rvpc; s32 j = (s32)(op & 0x80000000) >> 11 | (op & 0xff000) | (op >> 9 & 0x800) | (op >> 20 & 0x7fe); rvpc = ip + j; break; }
      case 0x67: v = rvpc; rvpc = (a + im) & ~1u; break;
      case 0x63: { int t; switch (f3) { case 0: t = a == b; break; case 1: t = a != b; break; case 4: t = (s32)a < (s32)b; break; case 5: t = (s32)a >= (s32)b; break; case 6: t = a < b; break; case 7: t = a >= b; break; default: goto ill; }
        if (t) { s32 j = (s32)(op & 0x80000000) >> 19 | (op << 4 & 0x800) | (op >> 20 & 0x7e0) | (op >> 7 & 0x1e); rvpc = ip + j; } goto done; }
      case 0x03: { u32 ad = a + im; int sz = 1 << (f3 & 3); if (f3 == 3 || f3 > 5) goto ill; if (ad & (sz - 1)) goto ill;
        u32 w = rd(ad, sz);
        v = f3 == 0 ? (u32)(s32)(int8_t)w : f3 == 1 ? (u32)(s32)(int16_t)w : f3 == 4 ? (w & 255) : f3 == 5 ? (w & 0xffff) : w; break; }
      case 0x23: { u32 ad = a + ((s32)(op & 0xfe000000) >> 20 | rd_); int sz = 1 << f3; if (f3 > 2) goto ill; if (ad & (sz - 1)) goto ill;
        wr(ad, b, sz); goto done; }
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
          case 12: v = !b ? ~0u : a == 0x80000000 && b == ~0u ? a : (u32)((s32)a / (s32)b); break; case 13: v = b ? a / b : ~0u; break;
          case 14: v = !b ? a : a == 0x80000000 && b == ~0u ? 0 : (u32)((s32)a % (s32)b); break; case 15: v = b ? a % b : a; break;
          case 256: v = a - b; break; case 261: v = (s32)a >> sh; break;
          case 0x10 << 3 | 2: v = b + (a << 1); break; case 0x10 << 3 | 4: v = b + (a << 2); break; case 0x10 << 3 | 6: v = b + (a << 3); break;
          case 0x20 << 3 | 7: v = a & ~b; break; case 0x20 << 3 | 6: v = a | ~b; break; case 0x20 << 3 | 4: v = ~(a ^ b); break;
          case 5 << 3 | 4: v = (s32)a < (s32)b ? a : b; break; case 5 << 3 | 5: v = a < b ? a : b; break; case 5 << 3 | 6: v = (s32)a > (s32)b ? a : b; break; case 5 << 3 | 7: v = a > b ? a : b; break;
          case 0x30 << 3 | 1: v = a << sh | a >> (-sh & 31); break; case 0x30 << 3 | 5: v = a >> sh | a << (-sh & 31); break;
          case 0x14 << 3 | 1: v = a | 1u << sh; break; case 0x24 << 3 | 1: v = a & ~(1u << sh); break; case 0x34 << 3 | 1: v = a ^ 1u << sh; break; case 0x24 << 3 | 5: v = a >> sh & 1; break;
          case 4 << 3 | 4: v = (a & 0xffff) | b << 16; break; case 4 << 3 | 7: v = (a & 255) | (b & 255) << 8; break;
          default: goto ill;
        } break; }
      case 0x0f: goto done;                       // fence、fence.i
      case 0x2f: { u32 f5 = op >> 27; if (f3 != 2) goto ill; if (a - 0x20000000u >= SRAM_SZ) goto ill; if (a & 3) goto ill;
        u32 *p = (u32 *)memp(a, 4, 1), o = *p;
        switch (f5) {
          case 2: v = o; rvres = 1; break;
          case 3: if (rvres) *p = b, v = 0; else v = 1; rvres = 0; break;
          case 0: *p = o + b; v = o; break; case 1: *p = b; v = o; break; case 4: *p = o ^ b; v = o; break; case 8: *p = o | b; v = o; break; case 12: *p = o & b; v = o; break;
          case 16: *p = (s32)o < (s32)b ? o : b; v = o; break; case 20: *p = (s32)o > (s32)b ? o : b; v = o; break; case 24: *p = o < b ? o : b; v = o; break; case 28: *p = o > b ? o : b; v = o; break;
          default: goto ill; }
        break; }
      case 0x73: switch (f3 == 2 && !(op >> 15 & 31) ? op >> 20 : 0) { case 0x301: v = 0x40901107; break; case 0xf12: v = 0x1b; break; case 0xf14: v = cur; break; default: goto ill; } break;
      default: goto ill;
    }
  if (rd_) rvx[rd_] = v;
done: return;
ill: ill0: die("RISC-V のコアが、実行できない命令か番地に来た", ip);
}
