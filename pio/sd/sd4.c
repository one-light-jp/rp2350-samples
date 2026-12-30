// SD カードの 4 ビットモードを PIO と DMA で動かす
#include "sd4.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "sd4.pio.h"

#define PIO_SD  pio0
enum { SM_CMD, SM_DAT };            // この PIO のステートマシンを 2 個使う

uint32_t sd_clock_hz;
static uint off_cmd, off_rd, off_wr;
static int dma_data, dma_crc;
static uint32_t rca, addr_shift;
static float clkdiv;

// ---- ステートマシンの用意 ----
static void sm_setup(uint sm, uint off, pio_sm_config c, uint pin, uint count) {
  sm_config_set_sideset_pins(&c, SD_CLK);
  sm_config_set_out_pins(&c, pin, count);
  sm_config_set_set_pins(&c, pin, count);
  sm_config_set_in_pins(&c, pin);
  sm_config_set_jmp_pin(&c, pin);
  sm_config_set_clkdiv(&c, clkdiv);
  pio_sm_init(PIO_SD, sm, off, &c);
  pio_sm_exec(PIO_SD, sm, pio_encode_set(pio_pins, (1u << count) - 1));
  pio_sm_exec(PIO_SD, sm, pio_encode_set(pio_pindirs, 0));
}

static void setup_cmd(void) {
  pio_sm_config c = sd_cmd_program_get_default_config(off_cmd);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_in_shift(&c, false, true, 8);
  pio_sm_set_enabled(PIO_SD, SM_CMD, false);
  sm_setup(SM_CMD, off_cmd, c, SD_CMD, 1);
}

// nibbles = 1 ブロックで動かす 4 ビットの個数
static void setup_dat(bool write, uint nibbles) {
  uint off = write ? off_wr : off_rd;
  pio_sm_config c = write ? sd_write_program_get_default_config(off) : sd_read_program_get_default_config(off);
  sm_config_set_out_shift(&c, false, true, 32);
  sm_config_set_in_shift(&c, false, true, write ? 8 : 32);
  sm_setup(SM_DAT, off, c, SD_DAT0, 4);
  pio_sm_put(PIO_SD, SM_DAT, nibbles - 1);
  pio_sm_exec_wait_blocking(PIO_SD, SM_DAT, pio_encode_out(pio_y, 32));
}

static void set_clock(float div) {
  clkdiv = div;
  sd_clock_hz = (uint32_t)(clock_get_hz(clk_sys) / 4 / div);
  setup_cmd();
}

// ---- 誤り検出 ----
static uint8_t crc7(const uint8_t *p, int n) {
  uint8_t c = 0;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = c & 0x80 ? (c << 1) ^ 0x12 : c << 1;
  }
  return c | 1;
}

// DAT0〜3 の 4 本分の CRC16 を、32 ビット (各線 8 ビット) ずつまとめて計算する
static uint64_t __not_in_flash_func(crc16x4)(const uint32_t *p, int words) {
  uint64_t c = 0;
  while (words--) {
    uint32_t d = __builtin_bswap32(*p++) ^ (uint32_t)(c >> 32);
    d ^= d >> 16;
    c = (c << 32) ^ d ^ ((uint64_t)d << 20) ^ ((uint64_t)d << 48);
  }
  return c;
}

// ---- コマンド ----
// len = 返事のバイト数 (0、6、17)。r に返事が入る
static bool command(uint cmd, uint32_t arg, int len, uint8_t *r) {
  uint8_t b[5] = { 0x40 | cmd, arg >> 24, arg >> 16, arg >> 8, arg };
  pio_sm_put(PIO_SD, SM_CMD, 63u << 16 | (len ? len * 8 - 2 : 0));
  pio_sm_put(PIO_SD, SM_CMD, 0xffff0000u | b[0] << 8 | b[1]);
  pio_sm_put(PIO_SD, SM_CMD, (uint32_t)b[2] << 24 | b[3] << 16 | b[4] << 8 | crc7(b, 5));
  pio_sm_set_enabled(PIO_SD, SM_CMD, true);
  bool ok = true;
  absolute_time_t limit = make_timeout_time_ms(10);
  for (int i = 0; i < len && ok; ) {
    if (!pio_sm_is_rx_fifo_empty(PIO_SD, SM_CMD)) r[i++] = pio_sm_get(PIO_SD, SM_CMD);
    else if (time_reached(limit)) ok = false;
  }
  if (!len) sleep_us(300);
  if (!ok) { setup_cmd(); return false; }
  pio_sm_set_enabled(PIO_SD, SM_CMD, false);
  return true;
}

// 48 ビットの返事。中身の 32 ビットを out に入れる
static bool command48(uint cmd, uint32_t arg, uint32_t *out) {
  uint8_t r[6];
  if (!command(cmd, arg, 6, r)) return false;
  if (cmd != 41 && r[5] != crc7(r, 5)) return false;
  if (out) *out = (uint32_t)r[1] << 24 | r[2] << 16 | r[3] << 8 | r[4];
  return true;
}
static bool app_command(uint cmd, uint32_t arg, uint32_t *out) {
  return command48(55, rca, NULL) && command48(cmd, arg, out);
}

// カードが次の命令を受けられるまで待つ
static bool wait_ready(void) {
  absolute_time_t limit = make_timeout_time_ms(1000);
  uint32_t st;
  do {
    if (command48(13, rca, &st) && (st >> 8 & 0x1f) == (1 | 4 << 1)) return true;
  } while (!time_reached(limit));
  return false;
}

// ---- データ ----
// data を運び終わると、続けて crc を運ぶ
static void start_dma(bool write, const void *data, uint words, uint32_t *crc) {
  for (int k = 1; k >= 0; k--) {
    int ch = k ? dma_crc : dma_data;
    dma_channel_config c = dma_channel_get_default_config(ch);
    channel_config_set_bswap(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(PIO_SD, SM_DAT, write));
    channel_config_set_read_increment(&c, write);
    channel_config_set_write_increment(&c, !write);
    channel_config_set_high_priority(&c, true);
    if (!k) channel_config_set_chain_to(&c, dma_crc);
    void *mem = k ? crc : (void *)data;
    uint n = k ? (write ? 3 : 2) : words;
    if (write) dma_channel_configure(ch, &c, &PIO_SD->txf[SM_DAT], mem, n, !k);
    else       dma_channel_configure(ch, &c, mem, &PIO_SD->rxf[SM_DAT], n, !k);
  }
}

static bool wait_until_read(void) {
  absolute_time_t limit = make_timeout_time_ms(500);
  while (dma_channel_is_busy(dma_data) || dma_channel_is_busy(dma_crc))
    if (time_reached(limit)) {
      dma_channel_abort(dma_data);
      dma_channel_abort(dma_crc);
      return false;
    }
  return true;
}

static bool crc_ok(const uint32_t *data, int words, const uint32_t *crc) {
  uint64_t got = (uint64_t)__builtin_bswap32(crc[0]) << 32 | __builtin_bswap32(crc[1]);
  return crc16x4(data, words) == got;
}

bool sd_read(uint32_t block, void *buf, uint32_t n) {
  static uint32_t crc[2][3];
  uint32_t *p = buf;
  if (!n) return true;
  setup_dat(false, 1024 + 16);
  start_dma(false, p, 128, crc[0]);
  bool ok = command48(18, block << addr_shift, NULL);
  if (ok) pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  for (uint32_t i = 0; i < n && ok; i++) {
    ok = wait_until_read();
    // 次のブロックを受けながら、今のブロックを確かめる
    if (ok && i + 1 < n) start_dma(false, p + 128 * (i + 1), 128, crc[(i + 1) & 1]);
    if (ok) ok = crc_ok(p + 128 * i, 128, crc[i & 1]);
  }
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  dma_channel_abort(dma_data);
  dma_channel_abort(dma_crc);
  command48(12, 0, NULL);
  return wait_ready() && ok;
}

static void put_crc(uint32_t *out, const uint32_t *data) {
  uint64_t c = crc16x4(data, 128);
  out[0] = __builtin_bswap32(c >> 32);
  out[1] = __builtin_bswap32((uint32_t)c);
  out[2] = 0xffffffff;                      // 終わりの印
}

bool sd_write(uint32_t block, const void *buf, uint32_t n) {
  static uint32_t crc[2][3];
  const uint32_t *p = buf;
  if (!n) return true;
  put_crc(crc[0], p);
  if (!command48(25, block << addr_shift, NULL)) return false;
  setup_dat(true, 1 + 7 + 1024 + 16 + 1);
  pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  bool ok = true;
  absolute_time_t limit;
  for (uint32_t i = 0; i < n && ok; i++) {
    pio_sm_put(PIO_SD, SM_DAT, 0xfffffff0);  // 始まりの印
    start_dma(true, p + 128 * i, 128, crc[i & 1]);
    // 送っている間に、次のブロックの CRC を計算しておく
    if (i + 1 < n) put_crc(crc[(i + 1) & 1], p + 128 * (i + 1));
    limit = make_timeout_time_ms(1000);
    while (pio_sm_is_rx_fifo_empty(PIO_SD, SM_DAT) && ok) ok = !time_reached(limit);
    if (ok) ok = pio_sm_get(PIO_SD, SM_DAT) >> 4 == 5;   // 010 + 終わりの 1
  }
  // 最後のブロックを書き終わるまで待つ
  limit = make_timeout_time_ms(1000);
  while (ok && pio_sm_get_pc(PIO_SD, SM_DAT) != off_wr + sd_write_offset_data) ok = !time_reached(limit);
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  dma_channel_abort(dma_data);
  dma_channel_abort(dma_crc);
  pio_sm_exec(PIO_SD, SM_DAT, pio_encode_set(pio_pindirs, 0));
  command48(12, 0, NULL);
  return wait_ready() && ok;
}

// ---- 初期化 ----
bool sd_init(void) {
  static bool once;
  if (!once) {
    once = true;
    pio_set_gpio_base(PIO_SD, SD_DAT0 + 3 > 31 ? 16 : 0);   // GP32 以上も使えるようにする
    pio_sm_claim(PIO_SD, SM_CMD);
    pio_sm_claim(PIO_SD, SM_DAT);
    off_cmd = pio_add_program(PIO_SD, &sd_cmd_program);
    off_rd = pio_add_program(PIO_SD, &sd_read_program);
    off_wr = pio_add_program(PIO_SD, &sd_write_program);
    dma_data = dma_claim_unused_channel(true);
    dma_crc = dma_claim_unused_channel(true);
    const uint pins[] = { SD_CLK, SD_CMD, SD_DAT0, SD_DAT0 + 1, SD_DAT0 + 2, SD_DAT0 + 3 };
    for (int i = 0; i < 6; i++) {
      pio_gpio_init(PIO_SD, pins[i]);
      gpio_pull_up(pins[i]);
      // 入力の同期回路は 2 サイクル遅れる。37.5 MHz では間に合わないので通さない
      hw_set_bits(&PIO_SD->input_sync_bypass, 1u << (pins[i] - pio_get_gpio_base(PIO_SD)));
    }
    gpio_set_drive_strength(SD_CLK, GPIO_DRIVE_STRENGTH_8MA);
  }
  // 最初は 400 kHz 以下
  rca = 0;
  set_clock(clock_get_hz(clk_sys) / 4 / 400000.0f);
  setup_dat(false, 128 + 16);
  pio_sm_set_consecutive_pindirs(PIO_SD, SM_CMD, SD_CLK, 1, true);
  sleep_ms(2);
  pio_sm_put(PIO_SD, SM_CMD, 95u << 16);      // 電源を入れたあとの空のクロック
  for (int i = 0; i < 3; i++) pio_sm_put(PIO_SD, SM_CMD, 0xffffffff);
  pio_sm_set_enabled(PIO_SD, SM_CMD, true);
  sleep_us(400);

  uint32_t v;
  uint8_t cid[17];
  command(0, 0, 0, NULL);
  if (!command48(8, 0x1aa, &v) || (v & 0xfff) != 0x1aa) return false;
  absolute_time_t limit = make_timeout_time_ms(1000);
  do {
    if (!app_command(41, 0x40300000, &v) || time_reached(limit)) return false;
  } while (!(v >> 31));
  addr_shift = v >> 30 & 1 ? 0 : 9;           // 2 GB 以下のカードは、バイトで数える
  if (!command(2, 0, 17, cid) || !command48(3, 0, &v)) return false;
  rca = v & 0xffff0000;
  if (!command48(7, rca, NULL) || !app_command(6, 2, NULL)) return false;   // 4 ビットにする

  // High Speed (最大 50 MHz) に切り替える。返事は 64 バイトのデータで届く
  static uint32_t sw[16], crc[3];
  start_dma(false, sw, 16, crc);
  if (!command48(6, 0x80fffff1, NULL)) return false;
  pio_sm_set_enabled(PIO_SD, SM_DAT, true);
  bool ok = wait_until_read() && crc_ok(sw, 16, crc);
  pio_sm_set_enabled(PIO_SD, SM_DAT, false);
  if (!ok || !wait_ready()) return false;
  bool high_speed = (((uint8_t *)sw)[16] & 15) == 1;
  uint32_t max_hz = high_speed ? 50000000 : 25000000;
  uint32_t div = (clock_get_hz(clk_sys) / 4 + max_hz - 1) / max_hz;
  set_clock(div);
  return true;
}
