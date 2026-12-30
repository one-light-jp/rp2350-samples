// 4 個のマイコンの printf を PIO で受け、USB の 5 つのシリアルポートに出す
//   ポート 0〜3: 各マイコンの出力をそのまま
//   ポート 4   : 全部をまとめて、時刻と名前を付けて 1 行ずつ
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "tusb.h"
#include "uart_rx.pio.h"

#define UARTS     4        // 受ける本数 (PIO 1 ブロックで 4 本まで)
#define ALL       UARTS    // まとめポートの番号
#define FIRST_PIN 16       // GP16〜19 で受ける
#define BAUD      115200   // 起動したときの速さ

static const char *const name[UARTS] = { "MOTOR", "SENSOR", "RADIO", "POWER" };
static struct { uint64_t t; uint len; char text[120]; } line[UARTS];

// たまった 1 行を、まとめポートへ
static void put_line(uint ch) {
  char out[160];
  uint32_t ms = (uint32_t)(line[ch].t / 1000);
  int n = snprintf(out, sizeof out, "[%5lu.%03lu] %-6s | %.*s\r\n",
                   (unsigned long)(ms / 1000), (unsigned long)(ms % 1000),
                   name[ch], (int)line[ch].len, line[ch].text);
  if (tud_cdc_n_write_available(ALL) >= (uint32_t)n) tud_cdc_n_write(ALL, out, n);
  line[ch].len = 0;
}

// 1 文字届いた
static void on_byte(uint ch, char c) {
  tud_cdc_n_write(ch, &c, 1);                      // 専用のポートへ
  if (line[ch].len == 0) line[ch].t = time_us_64(); // 行の最初の時刻
  if (c != '\r' && c != '\n') line[ch].text[line[ch].len++] = c;
  if (line[ch].len && (c == '\n' || line[ch].len == sizeof line[ch].text)) put_line(ch);
}

int main(void) {
  uint offset = pio_add_program(pio0, &uart_rx_program);  // プログラムは 1 つを 4 本で共用
  for (uint ch = 0; ch < UARTS; ch++) {
    pio_sm_claim(pio0, ch);
    uart_rx_program_init(pio0, ch, offset, FIRST_PIN + ch, BAUD);
  }
  tud_init(0);
  while (true) {
    tud_task();
    for (uint ch = 0; ch < UARTS; ch++)
      while (!pio_sm_is_rx_fifo_empty(pio0, ch))
        on_byte(ch, uart_rx_program_getc(pio0, ch));
    for (uint p = 0; p <= ALL; p++) tud_cdc_n_write_flush(p);
  }
}

// PC のターミナルで速さを変えたら、PIO の速さも合わせる
void tud_cdc_line_coding_cb(uint8_t port, cdc_line_coding_t const *cfg) {
  if (port < UARTS && cfg->bit_rate >= 300 && cfg->bit_rate <= 3000000)
    pio_sm_set_clkdiv(pio0, port, (float)clock_get_hz(clk_sys) / (8.0f * cfg->bit_rate));
}

// PC がポートを開いたら、名前を出す
void tud_cdc_line_state_cb(uint8_t port, bool dtr, bool rts) {
  (void)rts;
  if (!dtr) return;
  char s[32];
  int n = snprintf(s, sizeof s, "--- %s ---\r\n", port < UARTS ? name[port] : "ALL");
  tud_cdc_n_write(port, s, n);
}
