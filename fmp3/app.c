// Pico 2 で TOPPERS/FMP3 を動かす: 2 つのコアと、コアの間を引っ越すタスク
//
// HOME1_TASK はコア 0、HOME2_TASK はコア 1 で動き続ける。
// MOVE_TASK は LED を点滅させながら、5 秒ごとに隣のコアへ引っ越す。
// コア 0 にいる間は速く（0.1 秒ごと）、コア 1 にいる間はゆっくり（0.5 秒ごと）点滅する。
#include <kernel.h>
#include <t_syslog.h>
#include <t_stdlib.h>
#include <sil.h>
#include "syssvc/serial.h"
#include "syssvc/syslog.h"
#include "kernel_cfg.h"
#include "RP2350.h"
#include "app.h"

#define LED     25
#define SIO(n)  ((uint32_t *)(0xd0000000 + (n)))
#define PORT    1               // UART0。GP0 が送信、GP1 が受信

static volatile bool_t automatic = true;    // 5 秒ごとに引っ越す
static volatile bool_t go;                  // すぐに引っ越す
static volatile uint32_t loops[3], moves;   // 仕事をした回数（HOME1、HOME2、MOVE）と、引っ越した回数

void led_init(EXINF exinf) {
	sil_wrw_mem(RP2350_IO_BANK0_GPIO_CTRL(LED), 5);     // GPIO として使う
	sil_wrw_mem(RP2350_PADS_BANK0_GPIO(LED), 0x56);     // つながりを切る設定（ISO）を外す
	sil_wrw_mem(SIO(0x38), 1u << LED);                  // 出力にする
}

// 仕事の記録。コアごとに分けてあるので、2 つのコアが同時に書いても混ざらない
static struct { uint8_t who; HRTCNT start, end; } rec[2][64];
static volatile uint_t nrec[2];
static volatile bool_t recording;

// 計算の代わりに、決まった時間だけ CPU を使う
static void work(uint_t who, uint32_t us) {
	HRTCNT t = fch_hrt(), now;
	ID core;
	while ((HRTCNT)((now = fch_hrt()) - t) < us) ;
	loops[who]++;
	get_pid(&core);
	uint_t n = nrec[core - 1];
	if (recording && n < 64) {
		rec[core - 1][n].who = who;
		rec[core - 1][n].start = t;
		rec[core - 1][n].end = now;
		nrec[core - 1] = n + 1;
	}
}

// 引っ越さないタスク。同じプログラムを、2 つのコアで 1 つずつ動かす
void home_task(EXINF exinf) {
	for (;;) {
		work(exinf - 1, 2000);
		dly_tsk(8000);
	}
}

void move_task(EXINF exinf) {
	uint32_t stay = 0, blink = 0;
	ID core;
	for (;;) {
		get_pid(&core);                                 // 今いるコア。1 か 2
		work(2, 3000);
		if (++blink >= (core == PRC1 ? 10 : 50)) {
			blink = 0;
			sil_wrw_mem(SIO(0x28), 1u << LED);          // LED を反転する
		}
		if (go || (automatic && ++stay >= 500)) {
			go = false;
			stay = blink = 0;
			mig_tsk(TSK_SELF, core == PRC1 ? PRC2 : PRC1);  // ★ 隣のコアへ引っ越す
			moves++;
			get_pid(&core);
			syslog(LOG_NOTICE, "MOVE_TASK: コア %d に引っ越しました", core - 1);
		}
		dly_tsk(7000);
	}
}

static const char *const name[] = { "HOME1_TASK", "HOME2_TASK", "MOVE_TASK " };

static void status(void) {
	static const ID id[] = { HOME1_TASK, HOME2_TASK, MOVE_TASK };
	T_RTSK t;
	for (int i = 0; i < 3; i++) {
		ref_tsk(id[i], &t);
		syslog(LOG_NOTICE, "%s  コア %d  仕事 %u 回", name[i], t.prcid - 1, loops[i]);
	}
	syslog(LOG_NOTICE, "引っ越し %u 回", moves);
}

// 引っ越しの前後 80 ミリ秒を記録して、書き出す（時刻は、記録を始めてからのマイクロ秒）
static void record(void) {
	HRTCNT t0 = fch_hrt();
	automatic = false;
	nrec[0] = nrec[1] = 0;
	recording = true;
	dly_tsk(35000);
	go = true;
	dly_tsk(45000);
	recording = false;
	for (int c = 0; c < 2; c++)
		for (uint_t i = 0; i < nrec[c]; i++) {
			syslog(LOG_NOTICE, "コア %d  %s  %5d - %5d", c, name[rec[c][i].who], (int_t)(rec[c][i].start - t0), (int_t)(rec[c][i].end - t0));
			dly_tsk(10000);                             // 文字の送り出しを待つ
		}
}

void cmd_task(EXINF exinf) {
	char c;
	syslog_msk_log(LOG_UPTO(LOG_NOTICE), LOG_UPTO(LOG_EMERG));
	serial_opn_por(PORT);
	serial_ctl_por(PORT, IOCTL_CRLF | IOCTL_FCSND | IOCTL_FCRCV);
	syslog(LOG_NOTICE, "m: すぐに引っ越す  a: 自動の入り切り  s: 様子を見る  t: 記録を取る");
	for (;;) {
		if (serial_rea_dat(PORT, &c, 1) != 1) { dly_tsk(100000); continue; }
		switch (c) {
		case 'm': automatic = false; go = true; break;
		case 'a': automatic = !automatic; syslog(LOG_NOTICE, "自動の引っ越し: %s", automatic ? "入" : "切"); break;
		case 's': status(); break;
		case 't': record(); break;
		}
	}
}
