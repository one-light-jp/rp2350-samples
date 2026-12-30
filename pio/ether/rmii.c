// PIO で作る、100 Mbps のイーサネット。PIO がビットを、DMA がメモリーを受け持つ
#include <string.h>
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "rmii.h"
#include "rmii.pio.h"

#define PIN_MDC   14
#define PIN_MDIO  15
#define PIN_RXD   33        // RXD0、RXD1、CRS_DV
#define PIN_TXD   43        // TXD0、TXD1、TX_EN

#define RX   pio0
#define TX   pio1
enum { SM_RX, SM_MARK };                // pio0
enum { SM_TX, SM_RELAY1, SM_RELAY2 };   // pio1

#define RING_BITS 14                    // 受ける輪。16 KB で、一番長いフレームが 10 個入る
#define RING      (1u << RING_BITS)
#define ENDS_BITS 5                     // 終わりの場所の輪。32 個
#define ENDS      (1u << ENDS_BITS)
#define FRAME_MAX 1514                  // 宛先からデータの終わりまで

static uint8_t ring[RING] __attribute__((aligned(RING)));
static uint32_t ends[ENDS] __attribute__((aligned(ENDS * 4)));
static uint32_t txbuf[2][1 + (10 + FRAME_MAX + 4 + 3) / 4];
static uint ends_out, rx_from, tx_next, tx_offset, relay_offset;
static int dma_rx, dma_pop, dma_mark, dma_tx, dma_copy;

uint32_t rmii_bad;
int rmii_phase, rmii_score[6];

// ---- PHY の設定。MDC と MDIO の 2 本で、ゆっくり話す ----
static uint32_t mdio_bits(uint32_t out, int n, bool drive) {
  uint32_t in = 0;
  gpio_set_dir(PIN_MDIO, drive);
  while (n--) {
    gpio_put(PIN_MDIO, out >> n & 1);
    busy_wait_us_32(1);
    in = in << 1 | gpio_get(PIN_MDIO);
    gpio_put(PIN_MDC, 1);
    busy_wait_us_32(1);
    gpio_put(PIN_MDC, 0);
  }
  return in;
}

static uint16_t phy_read(uint reg) {    // PHY の番地は 0
  mdio_bits(0xffffffff, 32, true);
  mdio_bits(0x1800 | reg, 14, true);       // 01 10、番地 5 ビット、レジスター 5 ビット
  mdio_bits(0, 2, false);
  return (uint16_t)mdio_bits(0, 16, false);
}

static void phy_write(uint reg, uint16_t v) {
  mdio_bits(0xffffffff, 32, true);
  mdio_bits(0x5002u << 16 | reg << 18 | v, 32, true);
  gpio_set_dir(PIN_MDIO, false);
}

bool rmii_link(void) { return phy_read(1) & 1 << 2; }

// ---- 送る瞬間を選ぶ ----
// 時計の立ち上がりで動くか、立ち下がりで動くか。中継を何段通すか。組み合わせると、約 3.3 ns ずつずれた 6 通りになる
static void set_phase(int n) {
  static const struct { uint8_t fall, relays; } way[6] = { { 0, 0 }, { 1, 1 }, { 0, 2 }, { 1, 0 }, { 0, 1 }, { 1, 2 } };
  static const uint8_t ticks[] = { rmii_tx_offset_tick0, rmii_tx_offset_tick1, rmii_tx_offset_tick2, rmii_tx_offset_tick3,
    rmii_tx_offset_tick4, rmii_tx_offset_tick5, rmii_tx_offset_tick6, rmii_tx_offset_tick7 };
  uint relays = way[n].relays;
  uint clock = pio_encode_wait_gpio(!way[n].fall, CLK - 16);            // GPIO の番号は 16 から数える
  uint tick = relays ? pio_encode_wait_irq(true, false, 3 + relays) : clock;
  pio_set_sm_mask_enabled(TX, 7, false);
  TX->instr_mem[relay_offset] = clock;
  for (uint i = 0; i < count_of(ticks); i++) {  // 待つ相手だけを書き換える。サイドセットと待ち時間は残す
    uint wait = i == 0 && !relays ? pio_encode_wait_gpio(way[n].fall, CLK - 16) : tick;     // 中継なしなら、まず反対側へ動くのを待つ
    TX->instr_mem[tx_offset + ticks[i]] = (rmii_tx_program_instructions[ticks[i]] & 0x1f00) | wait;
  }
  pio_set_sm_mask_enabled(TX, 1u << SM_TX | (relays > 0) << SM_RELAY1 | (relays > 1) << SM_RELAY2, true);
  rmii_phase = n;
}

// ---- メモリーを写しながら、DMA に検査の値 (CRC-32) を計算させる ----
static void crc_begin(void) {
  dma_sniffer_enable(dma_copy, DMA_SNIFF_CTRL_CALC_VALUE_CRC32R, true);
  dma_sniffer_set_output_reverse_enabled(true);
  dma_sniffer_set_output_invert_enabled(true);
  dma_sniffer_set_data_accumulator(0xffffffff);
}

static void crc_copy(void *to, const void *from, uint n, bool step, uint wrap_bits) {
  dma_channel_config c = dma_channel_get_default_config(dma_copy);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
  channel_config_set_read_increment(&c, step);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, false, wrap_bits);
  channel_config_set_sniff_enable(&c, true);
  dma_channel_configure(dma_copy, &c, to, from, n, true);
  dma_channel_wait_for_finish_blocking(dma_copy);
}

// ---- 送る ----
void rmii_send(const struct pbuf *p) {
  static const uint8_t zero = 0;
  uint len = p->tot_len, all = MAX(len, 60);    // 短いフレームは 60 バイトまで 0 で埋める
  if (len > FRAME_MAX) return;
  uint32_t *buf = txbuf[tx_next];
  uint8_t *b = (uint8_t *)(buf + 1);
  uint head = 6 + ((1 - all) & 3);              // 合図の長さで、全体を 4 の倍数にそろえる。残りの 1 バイトは PIO が出す
  memset(b, 0x55, head);
  b += head;
  *b++ = 0xd5;
  crc_begin();
  for (const struct pbuf *q = p; q; q = q->next) {
    crc_copy(b, q->payload, q->len, true, 0);
    b += q->len;
  }
  if (all > len) { crc_copy(b, &zero, all - len, false, 0); b += all - len; }
  uint32_t crc = dma_sniffer_get_data_accumulator();
  memcpy(b, &crc, 4);
  uint bytes = head + 1 + all + 4;
  buf[0] = 2 * bytes - 1;
  dma_channel_wait_for_finish_blocking(dma_tx);         // 前のフレームを渡し終わるまで。間隔は PIO が守る
  dma_channel_transfer_from_buffer_now(dma_tx, buf, 1 + bytes / 4);
  tx_next ^= 1;
}

// ---- 受ける ----
// 次のフレームの長さ。なければ 0。始まりの場所は *from に入れる
static uint next_frame(uint *from) {
  uint in = (dma_hw->ch[dma_mark].write_addr - (uint32_t)(uintptr_t)ends) / 4 % ENDS;
  if (ends_out == in) return 0;
  uint end = ends[ends_out] % RING;
  ends_out = (ends_out + 1) % ENDS;
  *from = rx_from;
  rx_from = end;
  return (end - *from) % RING;
}

static bool copy_frame(uint8_t *to, uint from, uint len) {      // 写して、検査の値が合えば true
  uint32_t crc = 0;
  crc_begin();
  crc_copy(to, ring + from, len, true, RING_BITS);
  for (int i = 0; i < 4; i++) crc |= (uint32_t)ring[(from + len + i) % RING] << 8 * i;
  return crc == dma_sniffer_get_data_accumulator();
}

struct pbuf *rmii_receive(void) {
  uint from, len;
  while ((len = next_frame(&from))) {
    if (len < 64 || len > FRAME_MAX + 4) { rmii_bad++; continue; }
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)(len - 4), PBUF_RAM);
    if (!p) continue;                           // メモリーが足りなければ捨てる。相手が送り直す
    if (copy_frame(p->payload, from, len - 4)) return p;
    pbuf_free(p);
    rmii_bad++;
  }
  return NULL;
}

// ---- 6 通りを試す。PHY に、送った物をそのまま返してもらう ----
static int try_phase(int n) {
  static uint8_t data[128], back[sizeof data];
  struct pbuf p = { .payload = data, .len = sizeof data, .tot_len = sizeof data };
  uint32_t seed = 1;
  int good = 0;
  set_phase(n);
  for (int i = 0; i < RMII_TRIES; i++) {
    uint from, len;
    for (uint k = 0; k < sizeof data; k++) { seed = seed * 1103515245 + 12345; data[k] = (uint8_t)(seed >> 16); }
    busy_wait_us_32(3);
    while (next_frame(&from)) tight_loop_contents();            // 前の残りを捨てる
    rmii_send(&p);
    uint32_t t = time_us_32();
    while (!(len = next_frame(&from)) && time_us_32() - t < 40) tight_loop_contents();
    good += len == sizeof data + 4 && copy_frame(back, from, sizeof data) && !memcmp(data, back, sizeof data);
  }
  return good;
}

static void tune(void) {
  phy_write(0, 0x6100);                         // 折り返し、100 Mbps、全二重
  sleep_ms(5);
  for (int n = 0; n < 6; n++) rmii_score[n] = try_phase(n);
  int best = 0, top = -1;
  for (int n = 0; n < 6; n++) {                 // 一番よく届いた所。同じなら、両隣もよい所
    int v = rmii_score[n] * 1000 + rmii_score[(n + 1) % 6] + rmii_score[(n + 5) % 6];
    if (v > top) { top = v; best = n; }
  }
  set_phase(best);
}

// ---- 準備 ----
static void start_rx(void) {
  pio_set_gpio_base(RX, 16);
  for (uint p = PIN_RXD; p < PIN_RXD + 3; p++) { gpio_init(p); gpio_disable_pulls(p); }
  gpio_init(CLK);
  gpio_disable_pulls(CLK);

  dma_channel_config c = dma_channel_get_default_config(dma_rx);        // バイトを輪に書き続ける。終わりはない
  channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, true, RING_BITS);
  channel_config_set_dreq(&c, pio_get_dreq(RX, SM_RX, false));
  channel_config_set_high_priority(&c, true);
  dma_channel_configure(dma_rx, &c, ring, (io_rw_8 *)&RX->rxf[SM_RX] + 3, dma_encode_endless_transfer_count(), true);

  static uint32_t dummy;                        // 終わるたびに 1 回。FIFO を空にして、次の DMA を呼ぶ
  c = dma_channel_get_default_config(dma_pop);
  channel_config_set_read_increment(&c, false);
  channel_config_set_dreq(&c, pio_get_dreq(RX, SM_MARK, false));
  channel_config_set_chain_to(&c, dma_mark);
  dma_channel_configure(dma_pop, &c, &dummy, &RX->rxf[SM_MARK], 1, false);

  c = dma_channel_get_default_config(dma_mark); // 受ける DMA が今どこに書いているかを、記録する
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, true, ENDS_BITS + 2);
  channel_config_set_chain_to(&c, dma_pop);
  dma_channel_configure(dma_mark, &c, ends, &dma_hw->ch[dma_rx].write_addr, 1, false);
  dma_channel_start(dma_pop);

  uint off = pio_add_program(RX, &rmii_mark_program);
  pio_sm_config s = rmii_mark_program_get_default_config(off);
  pio_sm_init(RX, SM_MARK, off, &s);
  off = pio_add_program(RX, &rmii_rx_program);
  s = rmii_rx_program_get_default_config(off);
  sm_config_set_in_pins(&s, PIN_RXD);
  sm_config_set_jmp_pin(&s, PIN_RXD + 2);
  sm_config_set_in_shift(&s, true, true, 8);
  sm_config_set_fifo_join(&s, PIO_FIFO_JOIN_RX);
  pio_sm_init(RX, SM_RX, off, &s);
  pio_set_sm_mask_enabled(RX, 1u << SM_RX | 1u << SM_MARK, true);
}

static void start_tx(void) {
  pio_set_gpio_base(TX, 16);
  relay_offset = pio_add_program(TX, &rmii_relay1_program);
  pio_sm_config s = rmii_relay1_program_get_default_config(relay_offset);
  pio_sm_init(TX, SM_RELAY1, relay_offset, &s);
  uint off = pio_add_program(TX, &rmii_relay2_program);
  s = rmii_relay2_program_get_default_config(off);
  pio_sm_init(TX, SM_RELAY2, off, &s);

  tx_offset = pio_add_program(TX, &rmii_tx_program);
  s = rmii_tx_program_get_default_config(tx_offset);
  sm_config_set_out_pins(&s, PIN_TXD, 2);
  sm_config_set_set_pins(&s, PIN_TXD, 2);
  sm_config_set_sideset_pins(&s, PIN_TXD + 2);
  sm_config_set_out_shift(&s, true, true, 32);
  sm_config_set_fifo_join(&s, PIO_FIFO_JOIN_TX);
  for (uint p = PIN_TXD; p < PIN_TXD + 3; p++) {
    pio_gpio_init(TX, p);
    gpio_set_slew_rate(p, GPIO_SLEW_RATE_FAST);
  }
  pio_sm_set_consecutive_pindirs(TX, SM_TX, PIN_TXD, 3, true);
  pio_sm_init(TX, SM_TX, tx_offset, &s);

  dma_channel_config c = dma_channel_get_default_config(dma_tx);
  channel_config_set_dreq(&c, pio_get_dreq(TX, SM_TX, true));
  channel_config_set_high_priority(&c, true);
  dma_channel_configure(dma_tx, &c, &TX->txf[SM_TX], NULL, 0, false);
}

bool rmii_start(void) {
  gpio_init(PIN_MDC);
  gpio_set_dir(PIN_MDC, true);
  gpio_init(PIN_MDIO);
  int ms = 0;
  while (phy_read(2) != 0x0007) {               // PHY のリセットは、電源を入れて約 0.1 秒で解ける
    if (++ms > 500) return false;
    sleep_ms(1);
  }
  phy_write(0, 0x8000);                         // 設定を最初に戻す
  sleep_ms(1);
  while (phy_read(0) & 0x8000) tight_loop_contents();

  dma_rx = dma_claim_unused_channel(true);
  dma_pop = dma_claim_unused_channel(true);
  dma_mark = dma_claim_unused_channel(true);
  dma_tx = dma_claim_unused_channel(true);
  dma_copy = dma_claim_unused_channel(true);
  start_rx();
  start_tx();
  tune();
  phy_write(4, 0x0101);                         // 相手には「100 Mbps の全二重だけ」と伝える
  phy_write(0, 0x1200);                         // 相手と相談を始める
  return true;
}
