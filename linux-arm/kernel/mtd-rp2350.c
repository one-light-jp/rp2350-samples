// SPDX-License-Identifier: GPL-2.0
// RP2350 のフラッシュの、読み書きできる領域 (MTD)。上に JFFS2 を載せて使う
//
// 書き込みと消去の間は、フラッシュも、同じ線につながる PSRAM も読めない。カーネルはフラッシュに、
// スタックは PSRAM にあるので、割り込みを止め、起動プログラムが SRAM に残した関数にまかせる。
// 読み出しは、キャッシュを通さない番地から、ふつうのメモリーとして行う
#include <linux/irqflags.h>
#include <linux/module.h>
#include <linux/mtd/mtd.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/random.h>
#include <linux/sched.h>

#define PAGE_LEN	256			/* 1 回に書ける大きさ */
#define BLOCK_LEN	0x10000			/* 1 回に消す大きさ */
#define MAGIC		0x31574c46		/* "FLW1" */

struct rp2350_flash_ops {			/* 起動プログラム (boot/main.c) と同じ並び */
	u32 magic;
	void (*erase)(u32 ofs, u32 len);
	void (*program)(u32 ofs, u32 len);	/* buf の中身を書く */
	u8 *buf;				/* SRAM にある 256 バイト */
	u32 seed[8];				/* 乱数の種 */
};

struct rp2350_flash {
	struct mtd_info mtd;
	const u8 *base;
	u32 ofs;				/* フラッシュの先頭からの位置 */
	const struct rp2350_flash_ops *ops;
};

static int rp2350_flash_read(struct mtd_info *mtd, loff_t from, size_t len, size_t *retlen, u_char *buf)
{
	struct rp2350_flash *f = mtd->priv;

	memcpy(buf, f->base + (u32)from, len);
	*retlen = len;
	return 0;
}

static int rp2350_flash_write(struct mtd_info *mtd, loff_t to, size_t len, size_t *retlen, const u_char *buf)
{
	struct rp2350_flash *f = mtd->priv;
	u32 pos = to;

	while (len) {
		u32 in = pos % PAGE_LEN, n = min_t(u32, len, PAGE_LEN - in);
		unsigned long flags;

		local_irq_save(flags);
		memset(f->ops->buf, 0xff, PAGE_LEN);	/* 0xff の所は変わらない */
		memcpy(f->ops->buf + in, buf, n);
		f->ops->program(f->ofs + pos - in, PAGE_LEN);
		local_irq_restore(flags);

		if (memcmp(f->base + pos, buf, n))
			return -EIO;
		pos += n; buf += n; len -= n; *retlen += n;
		cond_resched();
	}
	return 0;
}

static int rp2350_flash_erase(struct mtd_info *mtd, struct erase_info *ei)
{
	struct rp2350_flash *f = mtd->priv;
	u32 pos = ei->addr, end = pos + ei->len;

	if (pos % BLOCK_LEN || end % BLOCK_LEN)
		return -EINVAL;
	for (; pos < end; pos += BLOCK_LEN) {
		unsigned long flags;

		local_irq_save(flags);
		f->ops->erase(f->ofs + pos, BLOCK_LEN);
		local_irq_restore(flags);
		cond_resched();
	}
	return 0;
}

static int rp2350_flash_probe(struct platform_device *pdev)
{
	struct resource *r = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	struct resource *t = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	struct rp2350_flash *f;

	if (!r || !t)
		return -EINVAL;
	f = devm_kzalloc(&pdev->dev, sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	f->base = (const u8 *)r->start;		/* MMU がないので、番地をそのまま使える */
	f->ofs = r->start & 0xffffff;
	f->ops = (const void *)t->start;
	if (f->ops->magic != MAGIC)
		return dev_err_probe(&pdev->dev, -ENODEV, "起動プログラムに、フラッシュを書く関数がありません\n");

	f->mtd.name = "data";
	f->mtd.type = MTD_NORFLASH;
	f->mtd.flags = MTD_CAP_NORFLASH;
	f->mtd.size = resource_size(r);
	f->mtd.erasesize = BLOCK_LEN;
	f->mtd.writesize = 1;
	f->mtd.writebufsize = PAGE_LEN;
	f->mtd.owner = THIS_MODULE;
	f->mtd.dev.parent = &pdev->dev;
	f->mtd.priv = f;
	f->mtd._read = rp2350_flash_read;
	f->mtd._write = rp2350_flash_write;
	f->mtd._erase = rp2350_flash_erase;
	return mtd_device_register(&f->mtd, NULL, 0);
}

static const struct of_device_id rp2350_flash_match[] = {
	{ .compatible = "raspberrypi,rp2350-flash" },
	{ }
};

static struct platform_driver rp2350_flash_driver = {
	.probe = rp2350_flash_probe,
	.driver = {
		.name = "rp2350-flash",
		.of_match_table = rp2350_flash_match,
		.suppress_bind_attrs = true,
	},
};
builtin_platform_driver(rp2350_flash_driver);

/* 起動プログラムが乱数の回路から取った種を、カーネルの乱数に混ぜる。1 回だけ使い、消す */
static int __init rp2350_seed(void)
{
	struct device_node *np = of_find_matching_node(NULL, rp2350_flash_match);
	struct rp2350_flash_ops *ops;
	struct resource t;

	if (!np || of_address_to_resource(np, 1, &t))
		return 0;
	ops = (void *)t.start;
	if (ops->magic == MAGIC) {
		add_bootloader_randomness(ops->seed, sizeof(ops->seed));
		memzero_explicit(ops->seed, sizeof(ops->seed));
	}
	return 0;
}
early_initcall(rp2350_seed);
