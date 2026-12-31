// SPDX-License-Identifier: GPL-2.0
// RP2350 のコア 1 を、Linux から使う。Linux はコア 0 だけで動き、コア 1 では別のプログラムを動かす
//
//   cat /lib/core1/led.bin > /dev/core1fw   プログラムを SRAM に置いて、コア 1 を起こす
//   echo rainbow > /dev/core1               文字を送る
//   cat /dev/core1                          文字を受け取る
//   : > /dev/core1fw                        止める
//   cat /dev/core1fw                        今のプログラムの名前
//
// やり取りは SRAM の輪 (リングバッファー) で行い、呼び鈴 (SIO のドアベル) で知らせる
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#define RING		1024
#define MAGIC		0x31504331		/* "1CP1" */
#define ALIAS_SET	0x2000			/* 周辺回路の、ビットを立てる/消すための番地 */
#define ALIAS_CLR	0x3000
#define PSM_FRCE_OFF	0x04
#define PSM_PROC1	BIT(24)
#define RESET_IO	(BIT(2) | BIT(11) | BIT(12) | BIT(13))	/* DMA、PIO0〜2。Linux は使わない */
#define RESET_DONE	0x08
#define FIFO_ST		0x50			/* SIO。コアごとに別の中身が見える */
#define FIFO_WR		0x54
#define FIFO_RD		0x58
#define BELL_OUT_SET	0x180
#define BELL_IN_CLR	0x18c

struct box {					/* core1/core1.h と同じ並び */
	u32 in_head, in_tail;			/* Linux → コア 1 */
	u32 out_head, out_tail;			/* コア 1 → Linux */
	u8 in[RING], out[RING];
};

struct header {					/* プログラムのファイルの先頭 */
	u32 magic, vectors, sp, entry;
	char name[16];
};

static struct box *box;
static void __iomem *psm, *resets, *sio;
static u8 *prog;
static u32 prog_size;
static bool running;
static DEFINE_MUTEX(fw_lock);			/* プログラムを入れ替えるのは 1 人ずつ */
static DEFINE_MUTEX(in_lock);
static DEFINE_MUTEX(out_lock);
static DECLARE_WAIT_QUEUE_HEAD(wq);

static irqreturn_t core1_bell(int irq, void *dev)
{
	writel(~0, sio + BELL_IN_CLR);
	wake_up_interruptible(&wq);
	return IRQ_HANDLED;
}

static void core1_stop(void)
{
	u32 v;

	running = false;
	writel(PSM_PROC1, psm + PSM_FRCE_OFF + ALIAS_SET);
	readl_poll_timeout(psm + PSM_FRCE_OFF, v, v & PSM_PROC1, 1, 1000);
	/* 動いたままの PIO と DMA も、最初の状態に戻す */
	writel(RESET_IO, resets + ALIAS_SET);
	writel(RESET_IO, resets + ALIAS_CLR);
	readl_poll_timeout(resets + RESET_DONE, v, (v & RESET_IO) == RESET_IO, 1, 1000);
	wake_up_interruptible(&wq);
}

static int fifo_pop(u32 *v)
{
	u32 st;
	int ret = readl_poll_timeout(sio + FIFO_ST, st, st & 1, 10, 100000);

	*v = readl(sio + FIFO_RD);
	return ret;
}

/* ブート ROM の中で待っているコア 1 に、始める場所を教える。手順は Pico SDK の multicore_launch_core1_raw と同じ */
static int core1_start(const struct header *h)
{
	const u32 cmd[] = { 0, 0, 1, h->vectors, h->sp, h->entry };
	int i, tries = 0;
	u32 v;

	memset(box, 0, sizeof(*box));
	wmb();
	writel(PSM_PROC1, psm + PSM_FRCE_OFF + ALIAS_CLR);
	if (fifo_pop(&v))			/* 準備ができると 0 を送ってくる */
		return -EIO;
	for (i = 0; i < ARRAY_SIZE(cmd); ) {
		if (!cmd[i]) {
			while (readl(sio + FIFO_ST) & 1)
				readl(sio + FIFO_RD);
			sev();
		}
		writel(cmd[i], sio + FIFO_WR);
		sev();
		if (fifo_pop(&v) || ++tries > 50)
			return -EIO;
		i = v == cmd[i] ? i + 1 : 0;
	}
	running = true;
	return 0;
}

static ssize_t fw_write(struct file *file, const char __user *buf, size_t len, loff_t *pos)
{
	const struct header *h = (void *)prog;

	if (*pos + len > prog_size)
		return -EFBIG;
	if (copy_from_user(prog + *pos, buf, len))
		return -EFAULT;
	if (!*pos && (len < sizeof(*h) || h->magic != MAGIC ||
		      h->entry - (u32)prog >= prog_size || h->vectors - (u32)prog >= prog_size ||
		      h->sp - (u32)prog > prog_size))
		return -ENOEXEC;		/* コア 1 用のプログラムではない */
	*pos += len;
	return len;
}

static ssize_t fw_read(struct file *file, char __user *buf, size_t len, loff_t *pos)
{
	char s[24];
	int n = scnprintf(s, sizeof(s), "%.15s\n", running ? ((struct header *)prog)->name : "stopped");

	return simple_read_from_buffer(buf, len, pos, s, n);
}

static int fw_open(struct inode *inode, struct file *file)
{
	if (!(file->f_mode & FMODE_WRITE))
		return 0;
	if (!mutex_trylock(&fw_lock))
		return -EBUSY;
	core1_stop();
	return 0;
}

static int fw_release(struct inode *inode, struct file *file)
{
	if (!(file->f_mode & FMODE_WRITE))
		return 0;
	if (file->f_pos && core1_start((struct header *)prog)) {
		core1_stop();
		pr_err("core1: コア 1 が起きません\n");
	}
	mutex_unlock(&fw_lock);
	return 0;
}

static const struct file_operations fw_fops = {
	.owner = THIS_MODULE, .open = fw_open, .release = fw_release, .read = fw_read, .write = fw_write,
};

static u32 out_len(void) { return READ_ONCE(box->out_head) - box->out_tail; }
static u32 in_room(void) { return RING - (box->in_head - READ_ONCE(box->in_tail)); }

static ssize_t core1_write(struct file *file, const char __user *buf, size_t len, loff_t *pos)
{
	size_t done = 0;
	int ret = 0;

	if (mutex_lock_interruptible(&in_lock))
		return -ERESTARTSYS;
	while (done < len) {
		u8 c;

		if (!running) { ret = -ENXIO; break; }
		if (!in_room()) {
			if (file->f_flags & O_NONBLOCK) { ret = -EAGAIN; break; }
			ret = wait_event_interruptible(wq, in_room() || !running);
			if (ret)
				break;
			continue;
		}
		if (get_user(c, buf + done)) { ret = -EFAULT; break; }
		box->in[box->in_head % RING] = c;
		wmb();				/* 中身が先、印が後 */
		WRITE_ONCE(box->in_head, box->in_head + 1);
		done++;
		if (done == len || !in_room())
			writel(1, sio + BELL_OUT_SET);
	}
	if (done)
		writel(1, sio + BELL_OUT_SET);
	mutex_unlock(&in_lock);
	return done ? done : ret;
}

static ssize_t core1_read(struct file *file, char __user *buf, size_t len, loff_t *pos)
{
	size_t done = 0;
	int ret = 0;

	if (mutex_lock_interruptible(&out_lock))
		return -ERESTARTSYS;
	if (!out_len()) {
		if (!running)
			ret = -ENXIO;
		else if (file->f_flags & O_NONBLOCK)
			ret = -EAGAIN;
		else
			ret = wait_event_interruptible(wq, out_len() || !running);
	}
	while (!ret && done < len && out_len()) {
		rmb();
		if (put_user(box->out[box->out_tail % RING], buf + done)) { ret = -EFAULT; break; }
		mb();
		WRITE_ONCE(box->out_tail, box->out_tail + 1);
		done++;
	}
	mutex_unlock(&out_lock);
	return done ? done : ret;
}

static __poll_t core1_poll(struct file *file, poll_table *pt)
{
	poll_wait(file, &wq, pt);
	return (out_len() ? EPOLLIN | EPOLLRDNORM : 0) | (in_room() ? EPOLLOUT | EPOLLWRNORM : 0) |
	       (running ? 0 : EPOLLHUP);
}

static const struct file_operations core1_fops = {
	.owner = THIS_MODULE, .read = core1_read, .write = core1_write, .poll = core1_poll,
	.fsync = noop_fsync,			/* Python の flush() が呼ぶ */
};

/* 番号は、romfs の /dev に作ってある名前と合わせる (user/mkromfs.py) */
static struct miscdevice core1_dev = { .minor = 240, .name = "core1", .fops = &core1_fops };
static struct miscdevice fw_dev = { .minor = 241, .name = "core1fw", .fops = &fw_fops };

static int core1_probe(struct platform_device *pdev)
{
	struct resource *r[5];
	int i, irq, ret;

	for (i = 0; i < 5; i++) {
		r[i] = platform_get_resource(pdev, IORESOURCE_MEM, i);
		if (!r[i])
			return -EINVAL;
	}
	box = (void *)r[0]->start;		/* MMU がないので、番地をそのまま使える */
	prog = (void *)r[1]->start;
	prog_size = resource_size(r[1]);
	sio = (void __iomem *)r[2]->start;
	psm = (void __iomem *)r[3]->start;
	resets = (void __iomem *)r[4]->start;

	memset(box, 0, sizeof(*box));
	core1_stop();
	writel(~0, sio + BELL_IN_CLR);
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	ret = devm_request_irq(&pdev->dev, irq, core1_bell, 0, "core1", NULL);
	if (ret)
		return ret;
	ret = misc_register(&core1_dev);
	return ret ? ret : misc_register(&fw_dev);
}

static const struct of_device_id core1_match[] = {
	{ .compatible = "raspberrypi,rp2350-core1" },
	{ }
};

static struct platform_driver core1_driver = {
	.probe = core1_probe,
	.driver = { .name = "rp2350-core1", .of_match_table = core1_match, .suppress_bind_attrs = true },
};
builtin_platform_driver(core1_driver);
