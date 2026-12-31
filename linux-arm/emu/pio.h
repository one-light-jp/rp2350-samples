// PIO 3 個の模擬実行。m33emu.c から読み込む。命令、遅れ、サイドセット、自動の出し入れ、FIFO の連結に対応
typedef struct { u32 clkdiv, exec, shift, pinctrl, x, y, osr, isr, pc, ocnt, icnt, dly, tx[8], rx[8], ntx, nrx, forced, hasf, irqw; u64 next; int on, stall; } Sm;
typedef struct { u32 mem[32], irq, base, fdebug, inte[2]; u64 out, oe; Sm s[4]; } Pio;
static Pio pio[3];
static void pinwatch(int pin, int v, u64 t);           // ピンが変わったときに呼ぶ (時刻は 1/256 サイクル)
static int pinlevel(int p) { for (int i = 0; i < 3; i++) if ((APB(0x40028004 + p * 8) & 31) == 6 + i) return pio[i].oe >> p & 1 && pio[i].out >> p & 1; return p < 32 ? gpio_out >> p & gpio_oe >> p & 1 : 0; }
static void setpins(int k, u32 at, u32 n, u32 v, int dir, u64 t) {
  Pio *p = &pio[k]; for (u32 i = 0; i < n; i++) { u32 g = p->base + ((at + i) & 31); if (g > 47) continue; int o = pinlevel(g);
    u64 *w = dir ? &p->oe : &p->out; *w = (*w & ~(1ull << g)) | (u64)(v >> i & 1) << g; if (pinlevel(g) != o) pinwatch(g, !o, t); }
}
static u32 pinsin(int k, u32 at) { u32 v = 0; for (int i = 0; i < 32; i++) { u32 g = pio[k].base + ((at + i) & 31); if (g < 48) v |= pinlevel(g) << i; } return v; }
static void smreset(Sm *s) { s->osr = s->isr = 0; s->ocnt = 32; s->icnt = 0; s->dly = 0; s->irqw = 0; }
static int txcap(Sm *s) { return s->shift >> 30 & 1 ? 8 : s->shift >> 31 ? 0 : 4; }
static int rxcap(Sm *s) { return s->shift >> 31 ? 8 : s->shift >> 30 & 1 ? 0 : 4; }
static u32 thr(u32 v) { return v ? v : 32; }
static int pullw(Sm *s) { if (!s->ntx) return 0; s->osr = s->tx[0]; memmove(s->tx, s->tx + 1, 28); s->ntx--; s->ocnt = 0; return 1; }
static int pushw(Sm *s) { if ((int)s->nrx >= rxcap(s)) return 0; s->rx[s->nrx++] = s->isr; s->isr = 0; s->icnt = 0; return 1; }
static void smstep(int k, int m, u64 t) {
  Pio *p = &pio[k]; Sm *s = &p->s[m];
  if (s->dly && !s->hasf) { s->dly--; return; }
  u32 i = s->hasf ? s->forced : p->mem[s->pc], op = i >> 13, d = i >> 8 & 31, sc = s->pinctrl >> 29, a = i & 31, b = i >> 5 & 7, jumped = 0; s->stall = 0;
  int opt = s->exec >> 30 & 1, was = s->hasf;
  if (sc && (!opt || d >> 4)) { u32 n = sc - opt; setpins(k, s->pinctrl >> 10 & 31, n, (d >> (5 - sc)) & ((1u << n) - 1), s->exec >> 29 & 1, t); }
  d &= (1u << (5 - sc)) - 1;
  u32 ab = s->shift >> 16 & 1, ap = s->shift >> 17 & 1, pt = thr(s->shift >> 25 & 31), it = thr(s->shift >> 20 & 31), right_o = s->shift >> 19 & 1, right_i = s->shift >> 18 & 1;
  switch (op) {
    case 0: { int c = 1; switch (b) { case 1: c = !s->x; break; case 2: c = s->x-- != 0; break; case 3: c = !s->y; break; case 4: c = s->y-- != 0; break; case 5: c = s->x != s->y; break;
        case 6: c = pinsin(k, s->exec >> 24 & 31) & 1; break; case 7: c = s->ocnt < pt; } if (c) s->pc = a, jumped = 1; break; }
    case 1: { u32 v = i >> 7 & 1; int src = i >> 5 & 3, ok = src == 0 ? (int)(p->base <= a ? pinlevel(a) : pinlevel(a)) : src == 1 ? pinsin(k, (s->pinctrl >> 15 & 31) + a) & 1 : src == 2 ? p->irq >> (a & 7) & 1 : 0;
      if (ok != (int)v) goto stall; if (src == 2 && v) p->irq &= ~(1u << (a & 7)); break; }
    case 2: { u32 n = thr(a), v = b == 0 ? pinsin(k, s->pinctrl >> 15 & 31) : b == 1 ? s->x : b == 2 ? s->y : b == 6 ? s->isr : b == 7 ? s->osr : 0; if (n < 32) v &= (1u << n) - 1;
      if (ab && s->icnt + n >= it && (int)s->nrx >= rxcap(s)) goto stall;
      s->isr = n == 32 ? v : right_i ? s->isr >> n | v << (32 - n) : s->isr << n | v; s->icnt = s->icnt + n > 32 ? 32 : s->icnt + n; if (ab && s->icnt >= it) pushw(s); break; }
    case 3: { u32 n = thr(a), v; if (ap && s->ocnt >= pt && !pullw(s)) goto stall;
      v = n == 32 ? s->osr : right_o ? s->osr & ((1u << n) - 1) : s->osr >> (32 - n); s->osr = n == 32 ? 0 : right_o ? s->osr >> n : s->osr << n; s->ocnt = s->ocnt + n > 32 ? 32 : s->ocnt + n;
      if (b == 0) setpins(k, s->pinctrl & 31, s->pinctrl >> 20 & 63, v, 0, t); if (b == 1) s->x = v; if (b == 2) s->y = v; if (b == 4) setpins(k, s->pinctrl & 31, s->pinctrl >> 20 & 63, v, 1, t);
      if (b == 5) s->pc = v & 31, jumped = 1; if (b == 6) s->isr = v, s->icnt = n; if (b == 7) { s->forced = v & 0xffff; s->hasf = 2; } break; }
    case 4: if (i & 0x1f && !(i >> 7 & 1)) die("PIO の、対応していない命令", i);
      if (!(i >> 7 & 1)) { if (i >> 6 & 1 && s->icnt < it) break; if (!pushw(s)) { if (i >> 5 & 1) goto stall; s->isr = 0; s->icnt = 0; } }
      else { if (i >> 6 & 1 && s->ocnt < pt) break; if (!pullw(s)) { if (i >> 5 & 1) goto stall; s->osr = s->x; s->ocnt = 0; } } break;
    case 5: { u32 src = i & 7, o = i >> 3 & 3, v = src == 0 ? pinsin(k, s->pinctrl >> 15 & 31) : src == 1 ? s->x : src == 2 ? s->y : src == 5 ? ((s->exec >> 5 & 3 ? s->nrx : s->ntx) < (s->exec & 31) ? ~0u : 0) : src == 6 ? s->isr : src == 7 ? s->osr : 0;
      if (o == 1) v = ~v; if (o == 2) { u32 q = 0; for (int j = 0; j < 32; j++) q |= (v >> j & 1) << (31 - j); v = q; }
      if (b == 0) setpins(k, s->pinctrl & 31, s->pinctrl >> 20 & 63, v, 0, t); if (b == 1) s->x = v; if (b == 2) s->y = v; if (b == 3) setpins(k, s->pinctrl & 31, s->pinctrl >> 20 & 63, v, 1, t);
      if (b == 4) { s->forced = v & 0xffff; s->hasf = 2; } if (b == 5) s->pc = v & 31, jumped = 1; if (b == 6) s->isr = v, s->icnt = 0; if (b == 7) s->osr = v, s->ocnt = 0; break; }
    case 6: { u32 n = a & 16 ? (a & 4) | ((a + m) & 3) : a & 7; if (i >> 6 & 1) p->irq &= ~(1u << n); else { if (!s->irqw) p->irq |= 1u << n; if (i >> 5 & 1) { s->irqw = 1; if (p->irq >> n & 1) goto stall; s->irqw = 0; } } break; }
    case 7: if (b == 0) setpins(k, s->pinctrl >> 5 & 31, s->pinctrl >> 26 & 7, a, 0, t); if (b == 1) s->x = a; if (b == 2) s->y = a; if (b == 4) setpins(k, s->pinctrl >> 5 & 31, s->pinctrl >> 26 & 7, a, 1, t); break;
  }
  if (s->hasf == 2) s->hasf = 1; else s->hasf = 0;     // OUT EXEC と MOV EXEC は、次の回に実行する
  if (!was || jumped) { if (!jumped) s->pc = s->pc == (s->exec >> 12 & 31) ? s->exec >> 7 & 31 : (s->pc + 1) & 31; }
  s->dly = d; return;
stall: s->stall = 1;
}
static void piorun(u64 until) {                        // 時刻 until (サイクル) まで進める
  until <<= 8; for (int k = 0; k < 3; k++) for (;;) {
    Pio *p = &pio[k]; Sm *b = 0; int m = 0; for (int i = 0; i < 4; i++) if (p->s[i].on && p->s[i].next < until && (!b || p->s[i].next < b->next)) b = &p->s[i], m = i;
    if (!b) break; u32 dv = b->clkdiv >> 8; if (!(dv >> 8)) dv |= 65536 << 8;
    smstep(k, m, b->next); b->next += dv;
    if (b->stall) { int all = 1; for (int i = 0; i < 4; i++) if (p->s[i].on && !p->s[i].stall) all = 0; u32 op = p->mem[b->pc] >> 13; if (all && (op == 3 || op == 4) && !b->ntx) b->next += (until > b->next ? (until - b->next + dv - 1) / dv * dv : 0); }   // データ待ちなら、まとめて進める
  }
}
static u32 piord(u32 a) {
  int k = (a >> 20 & 15) - 2; Pio *p = &pio[k]; a &= 0xfff; piorun(cyc);
  if (a == 0) { u32 v = 0; for (int i = 0; i < 4; i++) v |= (u32)p->s[i].on << i; return v; }
  if (a == 4) { u32 v = 0; for (int i = 0; i < 4; i++) { Sm *s = &p->s[i]; v |= ((int)s->nrx >= rxcap(s)) << i | (!s->nrx) << (8 + i) | ((int)s->ntx >= txcap(s)) << (16 + i) | (u32)(!s->ntx) << (24 + i); } return v; }
  if (a == 8) return p->fdebug; if (a == 12) { u32 v = 0; for (int i = 0; i < 4; i++) v |= (p->s[i].ntx | p->s[i].nrx << 4) << i * 8; return v; }
  if (a >= 0x20 && a < 0x30) { Sm *s = &p->s[a >> 2 & 3]; u32 v = s->rx[0]; if (s->nrx) memmove(s->rx, s->rx + 1, 28), s->nrx--; return v; }
  if (a == 0x30) return p->irq; if (a == 0x44) return 32 << 16 | 4 << 8 | 4 | 1u << 28; if (a == 0x168) return p->base;
  if (a >= 0xc8 && a < 0x128) { Sm *s = &p->s[(a - 0xc8) / 24]; switch ((a - 0xc8) % 24) { case 0: return s->clkdiv; case 4: return s->exec | (u32)s->stall << 31; case 8: return s->shift; case 12: return s->pc; case 16: return s->hasf ? s->forced : p->mem[s->pc]; default: return s->pinctrl; } }
  return 0;
}
static void piowr(u32 a, u32 v) {
  int k = (a >> 20 & 15) - 2, al = a >> 12 & 3; Pio *p = &pio[k]; a &= 0xfff; piorun(cyc);
  if (al) { u32 o = a == 8 || a == 0x30 ? 0 : piord((k + 2) << 20 | a); v = al == 1 ? o ^ v : al == 2 ? o | v : o & ~v; }
  if (a == 0) for (int i = 0; i < 4; i++) { Sm *s = &p->s[i]; int on = v >> i & 1; if (v >> (4 + i) & 1) smreset(s); if ((on && !s->on) || v >> (8 + i) & 1) s->next = cyc << 8; s->on = on; }
  else if (a == 8) p->fdebug &= ~v;
  else if (a >= 0x10 && a < 0x20) { Sm *s = &p->s[a >> 2 & 3]; if ((int)s->ntx < txcap(s)) { s->tx[s->ntx++] = v; if (s->next < cyc << 8) s->next = cyc << 8; } else p->fdebug |= 1u << (16 + (a >> 2 & 3)); }
  else if (a == 0x30) p->irq &= ~v; else if (a == 0x34) p->irq |= v; else if (a == 0x168) p->base = v & 16;
  else if (a >= 0x48 && a < 0xc8) p->mem[(a - 0x48) / 4] = v & 0xffff;
  else if (a >= 0xc8 && a < 0x128) { Sm *s = &p->s[(a - 0xc8) / 24]; switch ((a - 0xc8) % 24) { case 0: s->clkdiv = v; break; case 4: s->exec = v & 0x7fffffff; break; case 8: if ((s->shift ^ v) >> 30) s->ntx = s->nrx = 0; s->shift = v; break;
      case 16: s->forced = v & 0xffff; s->hasf = 1; s->dly = 0; { u64 n = s->next; smstep(k, s - p->s, cyc << 8); s->next = n; if (s->stall) s->hasf = 1; } break; case 20: s->pinctrl = v; } }
}
// ---- カラー LED (WS2812B) を GP44 につないだつもりで、線の長さから色を読む
static u32 ledv[64], ledbits, ledw, nframe, badled; static u64 ledlast, ledgap; static u64 ledt; static char *ledlog;
static void ledlatch(void) { if (ledbits >= 24) { static char b[600]; char *q = b; for (u32 i = 0; i < ledbits / 24 && i < 64; i++) { u32 g = ledv[i]; q += sprintf(q, " %02x%02x%02x", g >> 8 & 255, g >> 16, g & 255); }
    static char last[600]; nframe++; if (ledlast && ledt - ledlast > ledgap) ledgap = ledt - ledlast; ledlast = ledt; if (getenv("LEDS") && strcmp(b, last)) fprintf(stderr, "[LED %.3f 秒]%s\n", (ledt >> 8) / (MHZ * 1e6), b); strcpy(last, b); if (ledbits % 24) badled++; } ledbits = 0; }
static void pinwatch(int pin, int v, u64 t) {
  if (pin != 44) return; u32 d = (t - ledt) * 1000 / 256 / MHZ;                 // ナノ秒
  if (v) { if (d > 280000) ledlatch(); else if (ledbits && (d < 200 || d > 1500)) badled++; }
  else { if (d < 200 || d > 1200) badled++; ledw = ledw << 1 | (d > 550); if (!(++ledbits % 24) && ledbits <= 64 * 24) ledv[ledbits / 24 - 1] = ledw & 0xffffff; }
  ledt = t;
}
