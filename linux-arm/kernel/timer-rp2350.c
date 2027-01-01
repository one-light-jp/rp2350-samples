// SPDX-License-Identifier: GPL-2.0
/*
 * RP2350 の TIMER0 (1 マイクロ秒ごとに進む 64 ビットの時計) を、Linux の時計にする
 * 時刻は TIMERAWL、次の割り込みは ALARM0 (IRQ 0) を使う。1 us の刻みは、起動プログラムが用意しておく
 */
#include <linux/clockchips.h>
#include <linux/clocksource.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/reboot.h>
#include <linux/sched_clock.h>

#define ALARM0		0x10
#define ARMED		0x20		/* 1 を書くと、待っている割り込みを取り消す */
#define TIMERAWL	0x28
#define INTR		0x3c		/* 1 を書くと消える */
#define INTE		0x40
#define HZ_US		1000000
#define PSM_WDSEL	0x40018008
#define WATCHDOG_CTRL	0x400d8000
#define WATCHDOG_SCRATCH0 0x400d800c
#define BOOTSEL_MAGIC	0xb0075e10	/* 起動プログラム (boot/main.c) と同じ値 */

static void __iomem *base;

static u64 notrace rp2350_sched_clock(void)
{
	return readl_relaxed(base + TIMERAWL);
}

static int rp2350_next_event(unsigned long delta, struct clock_event_device *ce)
{
	u32 start = readl_relaxed(base + TIMERAWL);

	writel_relaxed(start + delta, base + ALARM0);
	/* 一致したときだけ鳴る。書く前に過ぎていたら 71 分後になるので、ここで断る */
	if (readl_relaxed(base + TIMERAWL) - start >= delta &&
	    readl_relaxed(base + ARMED) & 1) {
		writel_relaxed(1, base + ARMED);
		return -ETIME;
	}
	return 0;
}

static int rp2350_shutdown(struct clock_event_device *ce)
{
	writel_relaxed(1, base + ARMED);
	return 0;
}

static struct clock_event_device rp2350_ce = {
	.name			= "rp2350-timer",
	.rating			= 300,
	.features		= CLOCK_EVT_FEAT_ONESHOT,
	.set_next_event		= rp2350_next_event,
	.set_state_shutdown	= rp2350_shutdown,
	.set_state_oneshot	= rp2350_shutdown,
};

static irqreturn_t rp2350_timer_irq(int irq, void *dev)
{
	writel_relaxed(1, base + INTR);
	rp2350_ce.event_handler(&rp2350_ce);
	return IRQ_HANDLED;
}

/* 再起動。水晶の発振だけを残して、コア 1 も部品も全部リセットする。SCRATCH0 の値は残る */
static int rp2350_restart(struct notifier_block *nb, unsigned long mode, void *cmd)
{
	writel(cmd && !strcmp(cmd, "bootsel") ? BOOTSEL_MAGIC : 0, (void __iomem *)WATCHDOG_SCRATCH0);
	writel(0x01fffff3, (void __iomem *)PSM_WDSEL);
	writel(BIT(31), (void __iomem *)WATCHDOG_CTRL);
	return NOTIFY_DONE;
}

static struct notifier_block rp2350_restart_nb = { .notifier_call = rp2350_restart, .priority = 192 };

static int __init rp2350_timer_init(struct device_node *np)
{
	int irq, ret;

	base = of_iomap(np, 0);
	irq = irq_of_parse_and_map(np, 0);
	if (!base || !irq)
		return -EINVAL;

	sched_clock_register(rp2350_sched_clock, 32, HZ_US);
	ret = clocksource_mmio_init(base + TIMERAWL, "rp2350-timer", HZ_US, 300, 32,
				    clocksource_mmio_readl_up);
	if (ret)
		return ret;

	writel_relaxed(1, base + ARMED);
	writel_relaxed(1, base + INTR);
	ret = request_irq(irq, rp2350_timer_irq, IRQF_TIMER, "rp2350-timer", &rp2350_ce);
	if (ret)
		return ret;
	writel_relaxed(1, base + INTE);

	rp2350_ce.cpumask = cpumask_of(0);
	rp2350_ce.irq = irq;
	clockevents_config_and_register(&rp2350_ce, HZ_US, 4, 0x7fffffff);
	register_restart_handler(&rp2350_restart_nb);
	return 0;
}

TIMER_OF_DECLARE(rp2350, "raspberrypi,rp2350-timer", rp2350_timer_init);
