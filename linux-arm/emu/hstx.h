// DMA と HSTX のまね。ピンの信号を「模擬のテレビ」で読み戻し、絵にする。HSTX=絵.ppm で使う（HSTXF=何枚目か）。名前に %03d を入れると、4 枚ごとに全部残す
// ピン 8 本の 10 ビットずつを作り、GP12 青、GP14 クロック、GP16 赤、GP18 緑の配線として読む
static struct { u32 rd, wr, cnt, left, ctrl; int busy; } dch[16];
static u32 hxr[16], hxf[8]; static int hxn, hxon = -1; static u64 hxt, hxunder, hxbad, hxwords;
static u32 hxcmd, hxcnt, hxsh; static int hxused = -1; static int hxd[3];
static const char *hxout; static int hxwant, tvframe, tvx, tvy, tvde, tvhs, tvvs, tvhl, tvhw, tvvl, tvrow, tvmaxx, tvmaxy; static u64 tvlast, tvper, tvvlast, tvvper; static u8 tvpic[600][800][3];
static void dtrig(int c) { if (dch[c].ctrl & 1) dch[c].busy = 1, dch[c].left = dch[c].cnt & 0xfffffff; }
static u32 dmard(u32 b) { if (b >= 0x50000400u) return 0; int c = b >> 6 & 15; static const u8 M[4][4] = {{0, 1, 2, 3}, {3, 0, 1, 2}, {3, 2, 0, 1}, {3, 1, 2, 0}};
  switch (M[b >> 4 & 3][b >> 2 & 3]) { case 0: return dch[c].rd; case 1: return dch[c].wr; case 2: return dch[c].left; default: return dch[c].ctrl | dch[c].busy << 26; } }
static void dmawr(u32 b, u32 v) {
  if (b == 0x50000450u) { for (int c = 0; c < 16; c++) if (v >> c & 1) dtrig(c); return; } if (b >= 0x50000400u) return;
  int c = b >> 6 & 15; static const u8 M[4][4] = {{0, 1, 2, 3}, {3, 0, 1, 2}, {3, 2, 0, 1}, {3, 1, 2, 0}};
  switch (M[b >> 4 & 3][b >> 2 & 3]) { case 0: dch[c].rd = v; break; case 1: dch[c].wr = v; break; case 2: dch[c].cnt = v; break; default: dch[c].ctrl = v & 0x3ffffff; }
  if ((b >> 2 & 3) == 3 && v) dtrig(c);
}
static int dmaone(void) {                              // 1 回だけ運ぶ
  static int last; for (int k = 1; k <= 16; k++) { int c = (last + k) & 15; if (!dch[c].busy) continue; u32 t = dch[c].ctrl, q = t >> 17 & 63; if (q == 52 ? hxn > 7 : q != 63) continue;
    last = c; int sz = 1 << (t >> 2 & 3); u32 v = rd(dch[c].rd, sz); if (fault_ex) die("DMA が読めない番地", dch[c].rd); if (sz == 1) v *= 0x01010101u; else if (sz == 2) v *= 0x10001u;
    u32 w = dch[c].wr; if (t >> 4 & 1) dch[c].rd += sz; if (t >> 6 & 1) { u32 n = w + sz, g = t >> 8 & 15; dch[c].wr = g && t >> 12 & 1 ? (w & ~((1u << g) - 1)) | (n & ((1u << g) - 1)) : n; }
    int end = !--dch[c].left; if (end) dch[c].busy = 0;
    if (w == 0x50600004u) hxf[hxn++] = v; else if (w - 0x50000000u < 0x1000) dmawr(w, v); else wr(w, v, sz);
    if (end && (t >> 13 & 15) != c) dtrig(t >> 13 & 15); return 1; }
  return 0;
}
static int ones(u32 v) { return __builtin_popcount(v); }
static u32 tmds(int k, u32 d) {                        // 8 ビットを、0 と 1 の数がつり合う 10 ビットに (DVI 1.0 の決まり)
  u32 q = d & 1; int xn = ones(d) > 4 || (ones(d) == 4 && !(d & 1)); for (int i = 1; i < 8; i++) q |= ((q >> (i - 1) ^ d >> i ^ xn) & 1) << i;
  int n1 = ones(q), df = 2 * n1 - 8, m = !xn; u32 o;
  if (!hxd[k] || !df) { o = q ^ (m ? 0 : 255); o |= m << 8 | !m << 9; hxd[k] += m ? df : -df; }
  else if ((hxd[k] > 0) == (df > 0)) { o = (q ^ 255) | m << 8 | 512; hxd[k] += 2 * m - df; } else { o = q | m << 8; hxd[k] += -2 * !m + df; }
  return o;
}
static int untmds(u32 s) { u32 q = s >> 9 & 1 ? s ^ 255 : s, d = q & 1; for (int i = 1; i < 8; i++) d |= ((q >> i ^ q >> (i - 1) ^ !(s >> 8 & 1)) & 1) << i; return d; }
static void tvsave(void) { char nm[256]; snprintf(nm, sizeof nm, hxout, tvframe); FILE *f = fopen(nm, "wb"); fprintf(f, "P6\n%d %d\n255\n", tvmaxx, tvmaxy); for (int y = 0; y < tvmaxy; y++) fwrite(tvpic[y], 3, tvmaxx, f); fclose(f); }
static void tv(u16 *p) {                                                         // ピン 8 本の信号を読む
  for (int k = 0; k < 8; k += 2) if ((p[k] ^ p[k + 1]) != 1023) hxbad++;       // + と − が、逆さまか
  if (p[2] != 0x3e0 && p[2] != 0x1f) hxbad++;                                 // クロックは、半分が 0、半分が 1
  static const u16 C[4] = {0x354, 0xab, 0x154, 0x2ab}; int c = -1; for (int i = 0; i < 4; i++) if (p[0] == C[i]) c = i;
  if (c < 0) { if (tvde++ == 0) tvx = 0; if (tvx < 800 && tvrow < 600) tvpic[tvrow][tvx][0] = untmds(p[4]), tvpic[tvrow][tvx][1] = untmds(p[6]), tvpic[tvrow][tvx][2] = untmds(p[0]); tvx++; if (tvx > tvmaxx) tvmaxx = tvx; return; }
  if (p[4] != C[0] || p[6] != C[0]) hxbad++;
  if (tvde) tvde = 0, tvrow++, tvmaxy = tvrow > tvmaxy ? tvrow : tvmaxy;
  int hs = c & 1, vs = c >> 1; if (tvhs && !hs) tvper = hxwords - tvlast, tvlast = hxwords, tvvl++; if (!hs) tvhl++; else if (!tvhs) tvhw = tvhl, tvhl = 0; tvhs = hs;
  if (tvvs && !vs) { tvvper = hxwords - tvvlast; tvvlast = hxwords; if (tvframe && strchr(hxout, '%') && !(tvframe & 3)) tvsave(); if (++tvframe == hxwant + 1) tvsave(), fprintf(stderr, "\n[tv] %d 枚目: 絵 %d×%d、横 %llu 点で 1 行（同期 %u）、縦 %llu 行で 1 枚、間に合わない %llu 回、おかしい信号 %llu 個", hxwant, tvmaxx, tvmaxy, tvper, tvhw, tvvper / tvper, hxunder, hxbad); tvrow = 0; }
  tvvs = vs;
}
static int hxpop(u32 *v) { if (!hxn) return 0; *v = hxf[0]; memmove(hxf, hxf + 1, 28); hxn--; return 1; }
static void hxword(void) {                             // 10 ビット × 8 本を 1 回送る
  u32 csr = hxr[0], es = hxr[10], et = hxr[11], o, v;
  while (!hxcnt) { if (!hxpop(&v)) { if (hxwords) hxunder++; return; } hxcmd = v >> 12 & 15; if (hxcmd == 15) continue; if (hxcmd > 3) die("HSTX の知らない命令", v); hxcnt = v & 4095; hxused = -1; }
  int enc = hxcmd >> 1, rep = hxcmd & 1; u32 ns = enc ? es >> 24 & 31 : es >> 8 & 31, sh = enc ? es >> 16 & 31 : es & 31;
  if (hxused < 0 || (!rep && hxused >= (int)ns)) { if (!hxpop(&v)) { hxunder++; return; } hxsh = v; hxused = 0; }
  o = hxsh; if (enc) { o = 0; for (int k = 0; k < 3; k++) { u32 f = et >> k * 8, x = (u32)((u64)hxsh << 32 >> (f & 31) >> 32) | (u32)((u64)hxsh << 32 >> (f & 31)); int nb = f >> 5 & 7; o |= tmds(k, x & 255 & ~(127u >> nb)) << k * 10; } } else hxd[0] = hxd[1] = hxd[2] = 0;
  hxsh = sh ? hxsh >> sh | hxsh << (32 - sh) : hxsh; if (!rep) hxused++; hxcnt--;
  u16 pin[8] = {0}; int n = csr >> 16 & 31, sf = csr >> 8 & 31, dv = csr >> 28 ? csr >> 28 : 16, ph = csr >> 24 & 15;
  for (int i = 0; i < n; i++) { u32 w = sf * i % 32 ? o >> sf * i % 32 | o << (32 - sf * i % 32) : o;
    for (int p = 0; p < 8; p++) { u32 c = hxr[1 + p]; int h = (2 * i + ph) % (2 * dv), a = c >> 17 & 1 ? h >= dv : w >> (c & 31) & 1, b = c >> 17 & 1 ? (h + 1) % (2 * dv) >= dv : w >> (c >> 8 & 31) & 1; if (c >> 16 & 1) a = !a, b = !b;
      if ((APB(0x40028004 + (12 + p) * 8) & 31) == 0 && !(APB(0x40038004 + (12 + p) * 4) & 0x180)) pin[p] |= a << 2 * i | b << (2 * i + 1); } }
  hxwords++; tv(pin);
}
static void hxrun(void) {
  if (hxon < 0) { hxout = getenv("HSTX"); hxon = !!hxout; hxwant = getenv("HSTXF") ? atoi(getenv("HSTXF")) : 1; }
  if (!hxon) return; if (hxt + 5000 < cyc) hxt = cyc;
  while (hxt < cyc) { hxt += 5; for (int i = 0; i < 3; i++) dmaone(); if (hxr[0] & 1) hxword(); }   // DMA は、5 クロックに 3 回までと見積もる
}
