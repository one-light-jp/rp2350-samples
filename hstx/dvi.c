// HSTX で、テレビやディスプレイに映す（DVI、640×480、毎秒 60 画面）
//
// HSTX が、色を TMDS（HDMI の線を流れる信号）に変えて、GP12〜19 から送る。
// HSTX へデータを渡すのは DMA。1 画面分の「運ぶ物の一覧」を先に作っておき、
// 1 つ目の DMA が一覧を読んで、2 つ目の DMA に仕事を渡し続ける。始めたら、CPU は何もしない。
#include "dvi.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/structs/hstx_ctrl.h"
#include "hardware/structs/hstx_fifo.h"
#include "pico/stdlib.h"

// 画面の周りの、絵がない部分の長さ（VESA の 640×480、60 Hz）
enum { H_FRONT = 16, H_SYNC = 96, H_BACK = 48, H_PIX = 640, V_FRONT = 10, V_SYNC = 2, V_BACK = 33, V_PIX = 480 };

// HSTX への命令。下の 12 ビットに、送る個数を付ける
#define REPEAT 0x1000u      // 次の 1 語を、くり返し送る
#define TMDS   0x2000u      // 次の語からを色として、TMDS に変えて送る

// 絵がない間に送る、決まった 10 ビット × 3 色分。青の線が、横と縦の同期（H、V）を伝える
#define CTRL(blue) ((blue) | 0x354u << 10 | 0x354u << 20)
#define V1H1 CTRL(0x2abu)   // 同期なし
#define V1H0 CTRL(0x154u)   // 横の同期
#define V0H1 CTRL(0x0abu)   // 縦の同期
#define V0H0 CTRL(0x354u)   // 両方

static uint32_t line_blank[] = { REPEAT | H_FRONT, V1H1, REPEAT | H_SYNC, V1H0, REPEAT | (H_BACK + H_PIX), V1H1 };
static uint32_t line_vsync[] = { REPEAT | H_FRONT, V0H1, REPEAT | H_SYNC, V0H0, REPEAT | (H_BACK + H_PIX), V0H1 };
static uint32_t line_pixel[] = { REPEAT | H_FRONT, V1H1, REPEAT | H_SYNC, V1H0, REPEAT | H_BACK, V1H1, TMDS | H_PIX };

// DMA のレジスターと同じ並び。1 つで「どこから、どこへ、何個、どうやって」を表す
typedef struct { const volatile void *from; volatile void *to; uint32_t count, ctrl; } block_t;

#define BLOCKS (V_FRONT + V_SYNC + V_BACK + V_PIX * 2 + 1)
static uint16_t image[2][DVI_H][DVI_W];
static block_t list[2][BLOCKS];
static block_t *volatile next_list = list[0];   // 次の画面で使う一覧
static int reader, mover;                       // 一覧を読む DMA と、データを運ぶ DMA
static int back = 1;

static void make_list(int k) {
	dma_channel_config c = dma_channel_get_default_config(mover);
	channel_config_set_dreq(&c, DREQ_HSTX);                     // HSTX に空きがあるときだけ送る
	channel_config_set_chain_to(&c, reader);                    // 終わったら、一覧の次へ
	channel_config_set_high_priority(&c, true);
	uint32_t word = channel_config_get_ctrl_value(&c);
	channel_config_set_transfer_data_size(&c, DMA_SIZE_16);     // 16 ビットずつ書くと、両側に同じ値が写る。横が 2 倍になる
	uint32_t pixel = channel_config_get_ctrl_value(&c);

	block_t *b = list[k];
	volatile void *fifo = &hstx_fifo_hw->fifo;
	for (int y = 0; y < V_FRONT; y++) *b++ = (block_t){ line_blank, fifo, count_of(line_blank), word };
	for (int y = 0; y < V_SYNC; y++)  *b++ = (block_t){ line_vsync, fifo, count_of(line_vsync), word };
	for (int y = 0; y < V_BACK; y++)  *b++ = (block_t){ line_blank, fifo, count_of(line_blank), word };
	for (int y = 0; y < V_PIX; y++) {
		*b++ = (block_t){ line_pixel, fifo, count_of(line_pixel), word };
		*b++ = (block_t){ image[k][y / 2], fifo, DVI_W, pixel };    // 同じ行を 2 回送る。縦が 2 倍になる
	}
	// 一覧の終わり: next_list を reader の読む場所に書いて、次の画面を始める
	c = dma_channel_get_default_config(mover);
	channel_config_set_high_priority(&c, true);
	*b++ = (block_t){ &next_list, &dma_hw->ch[reader].al3_read_addr_trig, 1, channel_config_get_ctrl_value(&c) };
	hard_assert(b == list[k] + BLOCKS);
}

void dvi_start(void) {
	set_sys_clock_khz(126000, true);        // 点 1 つに 5 クロック。126 MHz ÷ 5 = 毎秒 2520 万個
	clock_configure_undivided(clk_hstx, 0, CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLK_SYS, 126 * MHZ);
	setup_default_uart();

	// 色の取り出し方: 16 ビットの赤 5、緑 6、青 5 ビットを、それぞれ回して上の桁にそろえる
	hstx_ctrl_hw->expand_tmds =
		4 << HSTX_CTRL_EXPAND_TMDS_L2_NBITS_LSB | 8  << HSTX_CTRL_EXPAND_TMDS_L2_ROT_LSB |  // 赤
		5 << HSTX_CTRL_EXPAND_TMDS_L1_NBITS_LSB | 3  << HSTX_CTRL_EXPAND_TMDS_L1_ROT_LSB |  // 緑
		4 << HSTX_CTRL_EXPAND_TMDS_L0_NBITS_LSB | 29 << HSTX_CTRL_EXPAND_TMDS_L0_ROT_LSB;   // 青
	hstx_ctrl_hw->expand_shift =
		2 << HSTX_CTRL_EXPAND_SHIFT_ENC_N_SHIFTS_LSB | 16 << HSTX_CTRL_EXPAND_SHIFT_ENC_SHIFT_LSB | // 1 語に点が 2 つ
		1 << HSTX_CTRL_EXPAND_SHIFT_RAW_N_SHIFTS_LSB | 0  << HSTX_CTRL_EXPAND_SHIFT_RAW_SHIFT_LSB;
	hstx_ctrl_hw->csr =
		5u << HSTX_CTRL_CSR_CLKDIV_LSB | 5u << HSTX_CTRL_CSR_N_SHIFTS_LSB | 2u << HSTX_CTRL_CSR_SHIFT_LSB | // 1 クロックに 2 ビットずつ、5 回で 10 ビット
		HSTX_CTRL_CSR_EXPAND_EN_BITS | HSTX_CTRL_CSR_EN_BITS;

	// ピンの割り当て。偶数のピンが +、次のピンが −（逆さまの信号）
	static const uint8_t lane_pin[3] = { 0, 6, 4 };     // 青 GP12、緑 GP18、赤 GP16
	for (int k = 0; k < 3; k++) {
		uint32_t bits = (k * 10) << HSTX_CTRL_BIT0_SEL_P_LSB | (k * 10 + 1) << HSTX_CTRL_BIT0_SEL_N_LSB;
		hstx_ctrl_hw->bit[lane_pin[k]] = bits;
		hstx_ctrl_hw->bit[lane_pin[k] + 1] = bits | HSTX_CTRL_BIT0_INV_BITS;
	}
	hstx_ctrl_hw->bit[2] = HSTX_CTRL_BIT0_CLK_BITS;     // クロック GP14
	hstx_ctrl_hw->bit[3] = HSTX_CTRL_BIT0_CLK_BITS | HSTX_CTRL_BIT0_INV_BITS;
	for (int p = 12; p < 20; p++) gpio_set_function(p, GPIO_FUNC_HSTX);

	reader = dma_claim_unused_channel(true);
	mover = dma_claim_unused_channel(true);
	make_list(0);
	make_list(1);
	dma_channel_config c = dma_channel_get_default_config(reader);
	channel_config_set_write_increment(&c, true);
	channel_config_set_ring(&c, true, 4);               // mover の 4 つのレジスターに、くり返し書く
	channel_config_set_high_priority(&c, true);
	dma_channel_configure(reader, &c, &dma_hw->ch[mover].read_addr, list[0], 4, true);
}

uint16_t *dvi_back(void) { return image[back][0]; }

void dvi_flip(void) {
	block_t *l = list[back];
	next_list = l;
	// reader が新しい一覧を読み始めたら、前の絵はもう使われない
	while ((uintptr_t)dma_hw->ch[reader].read_addr - (uintptr_t)l - 1 >= sizeof list[0] - 1) tight_loop_contents();
	back ^= 1;
}
