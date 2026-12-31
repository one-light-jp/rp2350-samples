#include "ft1248.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "ft1248.pio.h"

static PIO pio = pio1;
static uint sm, off_w, off_r, dma_tx, dma_rx;
static pio_sm_config cfg_w, cfg_r;

static pio_sm_config config(pio_sm_config c, uint pull_bits) {
  sm_config_set_out_pins(&c, FT_DATA, 8);
  sm_config_set_in_pins(&c, FT_DATA);
  sm_config_set_sideset_pins(&c, FT_SCLK);          // SCLK、SS_n の順
  sm_config_set_jmp_pin(&c, FT_MISO);
  sm_config_set_out_shift(&c, true, true, pull_bits);
  sm_config_set_in_shift(&c, false, true, 8);
  return c;
}

void ft_init(void) {
  pio_set_gpio_base(pio, 16);                       // GP16〜47 を使う
  sm = pio_claim_unused_sm(pio, true);
  off_w = pio_add_program(pio, &ft1248_write_program);
  off_r = pio_add_program(pio, &ft1248_read_program);
  cfg_w = config(ft1248_write_program_get_default_config(off_w), 8);
  cfg_r = config(ft1248_read_program_get_default_config(off_r), 32);
  ft_set_div(2);                                    // はじめは 12.5 MHz

  const uint64_t data = 0xffull << FT_DATA, clocks = 3ull << FT_SCLK, miso = 1ull << FT_MISO;
  pio_sm_set_pins_with_mask64(pio, sm, 1ull << FT_SS_N, data | clocks);
  pio_sm_set_pindirs_with_mask64(pio, sm, clocks, data | clocks | miso);
  for (uint p = FT_DATA; p <= FT_MISO; p++) {
    pio_gpio_init(pio, p);
    gpio_set_input_enabled(p, true);
    if (p != FT_SCLK) gpio_pull_up(p);
  }
  pio_set_input_sync_bypass_with_mask64(pio, data | miso, data | miso);   // 入力の 2 サイクルの遅れをなくす

  dma_tx = dma_claim_unused_channel(true);
  dma_channel_config t = dma_channel_get_default_config(dma_tx);
  channel_config_set_transfer_data_size(&t, DMA_SIZE_8);
  channel_config_set_dreq(&t, pio_get_dreq(pio, sm, true));
  dma_channel_configure(dma_tx, &t, &pio->txf[sm], NULL, 0, false);

  dma_rx = dma_claim_unused_channel(true);
  dma_channel_config r = dma_channel_get_default_config(dma_rx);
  channel_config_set_transfer_data_size(&r, DMA_SIZE_8);
  channel_config_set_read_increment(&r, false);
  channel_config_set_write_increment(&r, true);
  channel_config_set_dreq(&r, pio_get_dreq(pio, sm, false));
  dma_channel_configure(dma_rx, &r, NULL, &pio->rxf[sm], 0, false);
}

void ft_set_div(uint32_t div) {
  sm_config_set_clkdiv_int_frac8(&cfg_w, div, 0);
  sm_config_set_clkdiv_int_frac8(&cfg_r, div, 0);
}

bool ft_readable(void) {
  return !gpio_get(FT_MISO);                        // 選んでいない間、MISO は「届いている = 0」を表す
}

size_t ft_read(void *buf, size_t max) {
  if (!max || !ft_readable()) return 0;
  pio_sm_init(pio, sm, off_r, &cfg_r);
  dma_channel_transfer_to_buffer_now(dma_rx, buf, max);
  pio_sm_put(pio, sm, max - 1);
  pio_sm_put(pio, sm, 0x40);
  pio_sm_set_enabled(pio, sm, true);
  while (pio_sm_get_pc(pio, sm) != off_r + ft1248_read_offset_done) tight_loop_contents();
  while (!pio_sm_is_rx_fifo_empty(pio, sm)) tight_loop_contents();
  busy_wait_us_32(1);                               // DMA が最後の 1 バイトを書き終えるまで
  size_t n = (uint8_t *)dma_hw->ch[dma_rx].write_addr - (uint8_t *)buf;
  dma_channel_abort(dma_rx);
  pio_sm_set_enabled(pio, sm, false);
  return n;
}

void ft_read_all(void *buf, size_t n) {
  for (uint8_t *p = buf; n;) {
    size_t k = ft_read(p, n);
    p += k;
    n -= k;
  }
}

void ft_write_begin(void) {
  pio_sm_init(pio, sm, off_w, &cfg_w);
  pio_sm_set_enabled(pio, sm, true);
}

void ft_write_wait(void) {
  dma_channel_wait_for_finish_blocking(dma_tx);
}

void ft_write(const void *buf, size_t n) {
  ft_write_wait();
  if (n) dma_channel_transfer_from_buffer_now(dma_tx, buf, n);
}

void ft_write_end(void) {
  const uint32_t stall = 1u << (PIO_FDEBUG_TXSTALL_LSB + sm);
  ft_write_wait();
  while (!pio_sm_is_tx_fifo_empty(pio, sm)) tight_loop_contents();
  pio->fdebug = stall;                              // ここから後に止まったら、全部送り終えている
  while (!(pio->fdebug & stall)) tight_loop_contents();
  pio_sm_set_enabled(pio, sm, false);
  pio_sm_set_pindirs_with_mask64(pio, sm, 0, 0xffull << FT_DATA);     // 線を放してから
  pio_sm_set_pins_with_mask64(pio, sm, 1ull << FT_SS_N, 1ull << FT_SS_N);   // SS_n を 1 に戻す
}
