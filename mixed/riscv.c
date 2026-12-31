// コア 1（RISC-V）のプログラム。SRAM8 の 4 KB に、スタックも含めて入れる
#include "shared.h"

#define REG(a)    (*(volatile uint32_t *)(a))
#define CPUID     REG(0xd0000000)
#define GPIO_XOR  REG(0xd0000028)
#define FIFO_ST   REG(0xd0000050)
#define FIFO_WR   REG(0xd0000054)
#define FIFO_RD   REG(0xd0000058)
#define TIME_US   REG(0x400b0028)
#define CSR(name) ({ uint32_t v; __asm__ volatile("csrr %0, " name : "=r"(v)); v; })

// 最初に動く所。先頭に置く。スタックは、起こすときに Arm 側が決める
__attribute__((naked, section(".start"))) void _start(void) {
	__asm__ volatile(".option push\n.option norelax\nla gp, __global_pointer$\n.option pop\nj rv_main");
}

static uint32_t get(void) { while (!(FIFO_ST & 1)) ; return FIFO_RD; }
static void put(uint32_t v) {
	while (!(FIFO_ST & 2)) ;
	FIFO_WR = v;
	__asm__ volatile("slt x0, x0, x1");     // h3.unblock。Arm の SEV にあたる合図
}

__attribute__((noreturn, used)) void rv_main(void) {
	shared_t *s = (shared_t *)get();
	uint32_t t = TIME_US;
	for (;;) {
		while (!(FIFO_ST & 1))              // 仕事を待つ間、LED を点滅させる
			if (TIME_US - t >= 250000) { t += 250000; if (s->led < 32) GPIO_XOR = 1u << s->led; }
		uint32_t job = FIFO_RD, answer = 0, t0;
		put(job);                           // 用意ができた、と知らせて、
		while (s->go != job) ;              // 同時に始める
		t0 = TIME_US;
		switch (job) {
		case JOB_WHO:    s->misa = CSR("misa"); s->marchid = CSR("marchid"); answer = CPUID; break;
		case JOB_PLAIN:  for (uint32_t i = 0; i < TIMES; i++) s->plain++; break;
		case JOB_ATOMIC: for (uint32_t i = 0; i < TIMES; i++) __atomic_fetch_add(&s->atomic, 1, __ATOMIC_RELAXED); break;
		case JOB_FLOAT:  answer = job_float(); break;
		case JOB_BITS:   answer = job_bits(); break;
		}
		t0 = TIME_US - t0;
		put(answer);
		put(t0);
	}
}
