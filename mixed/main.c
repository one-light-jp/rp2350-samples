// コア 0 は Arm、コア 1 は RISC-V。2 種類の CPU を、1 つのチップで同時に動かす
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/structs/otp.h"
#include "hardware/structs/psm.h"
#include "hardware/structs/scb.h"
#include "shared.h"
#include "riscv_bin.h"

static shared_t s;

// コア 1 との受け渡し。SDK の multicore_fifo_*_blocking は、相手の合図を眠って待つ。
// Arm と RISC-V で合図が通じるかは資料に書かれていないので、眠らずに待ち、返事がなければあきらめる
static bool get(uint32_t *v) {
	uint32_t t = time_us_32();
	while (!multicore_fifo_rvalid()) {
		__sev();                            // 相手が眠っていたら、起きてもらう
		if (time_us_32() - t > 1000000) return false;
	}
	*v = sio_hw->fifo_rd;
	return true;
}
static void put(uint32_t v) {
	while (!multicore_fifo_wready()) tight_loop_contents();
	sio_hw->fifo_wr = v;
	__sev();
}

// コア 1 を RISC-V に切り替えて、プログラムを始める。うまくいかなければ、止まった所を返す
static const char *start_riscv(void) {
	uint32_t v;
	hw_set_bits(&otp_hw->archsel, OTP_ARCHSEL_CORE1_BITS);      // ★ 次に起きるとき、コア 1 は RISC-V
	hw_set_bits(&psm_hw->frce_off, PSM_FRCE_OFF_PROC1_BITS);    // コア 1 の電源を切って、
	while (!(psm_hw->frce_off & PSM_FRCE_OFF_PROC1_BITS)) ;
	hw_clear_bits(&psm_hw->frce_off, PSM_FRCE_OFF_PROC1_BITS);  // 入れ直す。ここで切り替わる
	if (!get(&v)) return "コア 1 が起きません";
	if (!(otp_hw->archsel_status & OTP_ARCHSEL_STATUS_CORE1_BITS)) return "コア 1 が Arm のままです";
	hw_clear_bits(&otp_hw->archsel, OTP_ARCHSEL_CORE1_BITS);    // 設定は再起動しても残る。次は Arm で起きるように、戻しておく

	memcpy((void *)RV_RAM, riscv_bin, sizeof riscv_bin);        // RISC-V のプログラムを RAM に置く
	__dmb();
	// 起動プログラム（ブート ROM）に、始め方を伝える。送った数が、そのまま返ってくれば次へ進む
	const uint32_t cmd[] = { 0, 0, 1, RV_RAM /* 割り込みの飛び先。使わない */, RV_RAM + RV_SIZE /* スタック */, RV_RAM /* 始める番地 */ };
	for (int i = 0, retry = 0; i < 6; ) {
		if (!cmd[i]) multicore_fifo_drain();
		put(cmd[i]);
		if (!get(&v)) return "コア 1 が合図に答えません";
		if (v == cmd[i]) i++;
		else if (i = 0, ++retry > 100) return "コア 1 の答えが違います";
	}
	put((uint32_t)&s);
	return NULL;
}

// 2 つのコアに、同時に仕事をさせる
static void both(uint32_t arm_job, uint32_t rv_job, uint32_t answer[2], uint32_t us[2]) {
	uint32_t v;
	put(rv_job);
	get(&v);                                // コア 1 の用意ができた
	s.go = rv_job;                          // 始め
	uint32_t t = time_us_32();
	answer[0] = 0;
	switch (arm_job) {
	case JOB_PLAIN:  for (uint32_t i = 0; i < TIMES; i++) s.plain++; break;
	case JOB_ATOMIC: for (uint32_t i = 0; i < TIMES; i++) __atomic_fetch_add(&s.atomic, 1, __ATOMIC_RELAXED); break;
	case JOB_FLOAT:  answer[0] = job_float(); break;
	case JOB_BITS:   answer[0] = job_bits(); break;
	}
	us[0] = time_us_32() - t;
	get(&answer[1]);
	get(&us[1]);
	s.go = 0;
}

int main(void) {
	uint32_t a[2] = {0}, us[2] = {0};
	stdio_init_all();
	s.led = 32;
#ifdef PICO_DEFAULT_LED_PIN
	gpio_init(PICO_DEFAULT_LED_PIN);
	gpio_set_dir(PICO_DEFAULT_LED_PIN, true);
	s.led = PICO_DEFAULT_LED_PIN;           // 点滅させるのは、RISC-V のコア
#endif
	const char *ng = start_riscv();
	for (;;) {
		sleep_ms(3000);
		if (ng) { printf("失敗: %s\n", ng); continue; }

		both(JOB_WHO, JOB_WHO, a, us);
		printf("\nコア 0: Arm     CPUID   = %08lx\n", (unsigned long)scb_hw->cpuid);
		printf("コア %lu: RISC-V  marchid = %08lx、misa = %08lx\n", (unsigned long)a[1], (unsigned long)s.marchid, (unsigned long)s.misa);

		s.plain = s.atomic = 0;
		both(JOB_PLAIN, JOB_PLAIN, a, us);
		both(JOB_ATOMIC, JOB_ATOMIC, a, us);
		printf("同じ数に %u 回ずつ足す: そのまま %lu、割り込めない足し算 %lu\n", TIMES, (unsigned long)s.plain, (unsigned long)s.atomic);

		both(JOB_FLOAT, JOB_BITS, a, us);
		printf("得意な方に: Arm が小数 (%lu) %lu us、RISC-V がビット (%lu) %lu us\n", (unsigned long)a[0], (unsigned long)us[0], (unsigned long)a[1], (unsigned long)us[1]);
		both(JOB_BITS, JOB_FLOAT, a, us);
		printf("逆にすると: Arm がビット (%lu) %lu us、RISC-V が小数 (%lu) %lu us\n", (unsigned long)a[0], (unsigned long)us[0], (unsigned long)a[1], (unsigned long)us[1]);
	}
}
