// Arm と RISC-V の両方が読む約束ごと
#pragma once
#include <stdint.h>

#define RV_RAM   0x20080000u    // RISC-V のプログラムとスタックの場所（SRAM8、4 KB）
#define RV_SIZE  4096u
#define TIMES    100000u        // コア 1 つが足す回数
#define BITS     50000u         // ビットを数える数の個数

enum { JOB_WHO = 1, JOB_PLAIN, JOB_ATOMIC, JOB_FLOAT, JOB_BITS };

typedef struct {
	volatile uint32_t go;       // 2 つのコアが、同時に始めるための合図
	volatile uint32_t plain;    // そのまま足す数
	uint32_t atomic;            // 割り込めない足し算で使う数
	uint32_t misa, marchid;     // RISC-V のコアの名のり
	uint32_t led;               // RISC-V のコアが点滅させるピン（32 以上なら、なし）
} shared_t;

// 小数の計算: マンデルブロ集合の 32×24 点。答えは、くり返しの合計
static inline uint32_t job_float(void) {
	uint32_t sum = 0;
	for (int py = 0; py < 24; py++)
		for (int px = 0; px < 32; px++) {
			float cx = px * 0.09375f - 2.25f, cy = py * 0.09375f - 1.125f, x = 0, y = 0;
			int n = 0;
			for (; n < 32; n++) {
				float xx = x * x, yy = y * y;
				if (xx + yy > 4.0f) break;
				y = 2 * x * y + cy;
				x = xx - yy + cx;
			}
			sum += n;
		}
	return sum;
}

// ビットの計算: 乱数を作り、1 のビットを数える
static inline uint32_t job_bits(void) {
	uint32_t v = 1, sum = 0;
	for (uint32_t i = 0; i < BITS; i++) {
		v ^= v << 13; v ^= v >> 17; v ^= v << 5;
		sum += __builtin_popcount(v);
	}
	return sum;
}
