// SPDX-License-Identifier: GPL-2.0
// RP2350 の USB (12 Mbps) を、Linux の USB デバイスの仕組み (gadget) から使うためのドライバー
//
// USB の回路には 4 KB のメモリーがあり、PC と受け渡すデータはそこに置く。各方向に 64 バイトの
// 置き場を 1 つずつ割り当てる。「使ってよい」の印 (AVAILABLE) を立てると、回路が PC と送受信し、
// 終わると印を消して割り込みを出す。用意がないときは、回路が PC へ「あとで」(NAK) と返す
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/usb/ch9.h>
#include <linux/usb/gadget.h>

#define NEP		16			/* 番号 0〜15。それぞれに IN と OUT がある */
#define MPS		64
#define ALIAS_SET	0x2000			/* ビットを立てる/消すための番地 */
#define ALIAS_CLR	0x3000
#define RESET_USB	BIT(28)
#define RESET_DONE	0x08

/* 4 KB のメモリー */
#define EP_CTRL(i)	((i) * 4)		/* i = 番号 * 2 + (OUT なら 1)。番号 0 にはない */
#define EP_ENABLE	BIT(31)
#define EP_INT_1BUF	BIT(29)
#define BUF_CTRL(i)	(0x80 + (i) * 4)
#define BC_FULL		BIT(15)
#define BC_PID1		BIT(13)
#define BC_STALL	BIT(11)
#define BC_AVAIL	BIT(10)
#define BC_LEN		0x3ff
#define EP0_BUF		0x100			/* 番号 0 は、IN と OUT で共用 */
#define EP_BUF(i)	(0x180 + ((i) - 2) * MPS)

/* レジスター */
#define ADDR		0x00
#define MAIN_CTRL	0x40
#define SIE_CTRL	0x4c
#define SIE_EP0_INT	BIT(29)
#define SIE_PULLUP	BIT(16)
#define SIE_RESUME	BIT(12)
#define SIE_STATUS	0x50
#define ST_RESET	BIT(19)
#define ST_SETUP	BIT(17)
#define ST_RESUME	BIT(11)
#define ST_SUSPENDED	BIT(4)
#define SOF_RD		0x48
#define BUFF_STATUS	0x58
#define EP_ABORT	0x60
#define EP_ABORT_DONE	0x64
#define STALL_ARM	0x68
#define MUXING		0x74			/* TO_PHY | SOFTCON */
#define PWR		0x78			/* VBUS は、いつもあることにする */
#define INTE		0x90
#define INTS		0x98
#define INT_SETUP	BIT(16)
#define INT_RESUME	BIT(15)
#define INT_SUSPEND	BIT(14)
#define INT_RESET	BIT(12)
#define INT_BUFF	BIT(4)

struct rp_req {
	struct usb_request req;
	struct list_head list;
};

struct rp_ep {
	struct usb_ep ep;
	struct list_head queue;
	char name[8];
	u8 i;					/* 番号 * 2 + (OUT なら 1) */
	bool on, busy, halted, wedged, zlp;
	u32 pid;				/* 次のパケットの DATA0/1 */
};

struct rp_udc {
	struct usb_gadget gadget;
	struct usb_gadget_driver *driver;
	void __iomem *mem, *reg, *resets;
	spinlock_t lock;
	struct rp_ep ep[NEP * 2];		/* 番号 0 は ep[0] だけを使う */
	enum { IDLE, DATA_IN, DATA_OUT, STATUS_IN, STATUS_OUT, ANSWER } ep0;	/* ANSWER: 自分で返す答えを送っている */
	u8 new_addr;
};

#define to_ep(e)	container_of(e, struct rp_ep, ep)
#define to_udc(g)	container_of(g, struct rp_udc, gadget)
#define to_req(r)	container_of(r, struct rp_req, req)

static struct rp_udc *ep_udc(struct rp_ep *ep)
{
	return container_of(ep - (ep->i > 1 ? ep->i : 0), struct rp_udc, ep[0]);
}

static bool is_in(struct rp_ep *ep) { return !(ep->i & 1); }

/* ---- 回路とのやり取り。どれも lock を取ってから呼ぶ */

/* 置き場を回路に渡す。回路の時計 (48 MHz) は CPU より遅いので、中身を書いてから 1 刻み待って、印を立てる */
static void buf_arm(struct rp_udc *udc, int i, u32 v)
{
	writel(v, udc->mem + BUF_CTRL(i));
	readl(udc->mem + BUF_CTRL(i));
	ndelay(100);
	writel(v | BC_AVAIL, udc->mem + BUF_CTRL(i));
}

/* 渡した置き場を取り戻す */
static void buf_abort(struct rp_udc *udc, int i)
{
	int n;

	if (readl(udc->mem + BUF_CTRL(i)) & BC_AVAIL) {
		writel(BIT(i), udc->reg + EP_ABORT + ALIAS_SET);
		for (n = 0; n < 200 && !(readl(udc->reg + EP_ABORT_DONE) & BIT(i)); n++)
			udelay(1);
		writel(0, udc->mem + BUF_CTRL(i));
		writel(BIT(i), udc->reg + EP_ABORT_DONE + ALIAS_CLR);
		writel(BIT(i), udc->reg + EP_ABORT + ALIAS_CLR);
	} else {
		writel(0, udc->mem + BUF_CTRL(i));
	}
	writel(BIT(i), udc->reg + BUFF_STATUS + ALIAS_CLR);
}

static void __iomem *ep_buf(struct rp_udc *udc, int i)
{
	return udc->mem + (i < 2 ? EP0_BUF : EP_BUF(i));
}

/* 待っている先頭の 1 つについて、次のパケットを始める */
static void ep_start(struct rp_udc *udc, struct rp_ep *ep, int i)
{
	struct usb_request *req;
	u32 n = MPS;

	if (ep->busy || ep->halted || list_empty(&ep->queue))
		return;
	req = &list_first_entry(&ep->queue, struct rp_req, list)->req;
	ep->busy = true;
	if (!(i & 1)) {
		n = min_t(u32, req->length - req->actual, ep->ep.maxpacket);
		memcpy_toio(ep_buf(udc, i), req->buf + req->actual, n);
		/* ちょうど 64 バイトで終わるとき、頼まれていれば、空のパケットで終わりを知らせる */
		ep->zlp = req->zero && n == ep->ep.maxpacket && req->actual + n == req->length;
		n |= BC_FULL;
	} else {
		n = ep->ep.maxpacket;
	}
	buf_arm(udc, i, n | ep->pid);
	ep->pid ^= BC_PID1;
}

static void req_done(struct rp_udc *udc, struct rp_ep *ep, struct rp_req *r, int status)
{
	list_del_init(&r->list);
	if (r->req.status == -EINPROGRESS)
		r->req.status = status;
	spin_unlock(&udc->lock);
	usb_gadget_giveback_request(&ep->ep, &r->req);
	spin_lock(&udc->lock);
}

static void ep_flush(struct rp_udc *udc, struct rp_ep *ep, int status)
{
	if (ep->i < 2) {
		buf_abort(udc, 0);
		buf_abort(udc, 1);
	} else {
		buf_abort(udc, ep->i);
	}
	ep->busy = false;
	while (!list_empty(&ep->queue))
		req_done(udc, ep, list_first_entry(&ep->queue, struct rp_req, list), status);
}

/* 1 パケット終わった。頼まれた分が全部済んだら true */
static bool ep_packet(struct rp_udc *udc, struct rp_ep *ep, int i, struct usb_request *req)
{
	u32 n = readl(udc->mem + BUF_CTRL(i)) & BC_LEN;

	if (!(i & 1)) {
		req->actual += n;
		return req->actual == req->length && !ep->zlp;
	}
	if (n > req->length - req->actual) {
		req->status = -EOVERFLOW;
		n = req->length - req->actual;
	}
	memcpy_fromio(req->buf + req->actual, ep_buf(udc, i), n);
	req->actual += n;
	return n < ep->ep.maxpacket || req->actual == req->length;
}

static void ep_irq(struct rp_udc *udc, struct rp_ep *ep)
{
	struct rp_req *r;

	if (!ep->busy || list_empty(&ep->queue))
		return;
	ep->busy = false;
	r = list_first_entry(&ep->queue, struct rp_req, list);
	if (ep_packet(udc, ep, ep->i, &r->req)) {
		/* 次の分を先に始めてから知らせる。その方が、間が空かない */
		list_del_init(&r->list);
		ep_start(udc, ep, ep->i);
		req_done(udc, ep, r, 0);
	} else {
		ep_start(udc, ep, ep->i);
	}
}

/* ---- 番号 0 (PC からの設定) */

static void ep0_stall(struct rp_udc *udc)
{
	udc->ep0 = IDLE;
	writel(3, udc->reg + STALL_ARM);
	writel(BC_STALL, udc->mem + BUF_CTRL(0));
	writel(BC_STALL, udc->mem + BUF_CTRL(1));
}

static void ep0_status(struct rp_udc *udc, bool in)
{
	udc->ep0 = in ? STATUS_IN : STATUS_OUT;
	buf_arm(udc, !in, BC_PID1 | (in ? BC_FULL : 0));
}

static void ep0_irq(struct rp_udc *udc, int i)
{
	struct rp_ep *ep = &udc->ep[0];
	struct rp_req *r = list_first_entry_or_null(&ep->queue, struct rp_req, list);

	switch (udc->ep0) {
	case DATA_IN:
	case DATA_OUT:
		if (i != (udc->ep0 == DATA_OUT) || !r || !ep->busy)
			return;
		ep->busy = false;
		if (!ep_packet(udc, ep, i, &r->req)) {
			ep_start(udc, ep, i);
			return;
		}
		if (udc->ep0 == DATA_IN) {
			ep0_status(udc, false);
			req_done(udc, ep, r, 0);
		} else {
			/* 中身を確かめてもらってから「受け取った」と返す。断られたら、もう STALL になっている */
			udc->ep0 = STATUS_IN;
			req_done(udc, ep, r, 0);
			if (udc->ep0 == STATUS_IN)
				ep0_status(udc, true);
		}
		return;
	case ANSWER:
		ep0_status(udc, false);
		return;
	case STATUS_IN:
		if (udc->new_addr) {		/* 新しい番地は、返事をし終わってから使う */
			writel(udc->new_addr, udc->reg + ADDR);
			udc->new_addr = 0;
		}
		fallthrough;
	case STATUS_OUT:
		udc->ep0 = IDLE;
		if (r)
			req_done(udc, ep, r, 0);
		return;
	default:
		return;
	}
}

static struct rp_ep *find_ep(struct rp_udc *udc, u16 index)
{
	int n = index & 15;
	struct rp_ep *ep = &udc->ep[n ? n * 2 + !(index & USB_DIR_IN) : 0];

	return !n || ep->on ? ep : NULL;
}

static void ep_halt(struct rp_udc *udc, struct rp_ep *ep, bool on)
{
	ep->halted = on;
	if (on) {
		writel(BC_STALL, udc->mem + BUF_CTRL(ep->i));
		return;
	}
	ep->wedged = false;
	ep->pid = 0;
	buf_abort(udc, ep->i);
	ep->busy = false;
	ep_start(udc, ep, ep->i);
}

/* 自分で答える物なら 0、断るなら負、gadget に任せるなら 1 を返す */
static int own_setup(struct rp_udc *udc, struct usb_ctrlrequest *c)
{
	u16 value = le16_to_cpu(c->wValue), index = le16_to_cpu(c->wIndex);
	struct rp_ep *ep;
	u8 answer[2] = { 0 };

	if ((c->bRequestType & USB_TYPE_MASK) != USB_TYPE_STANDARD)
		return 1;
	switch (c->bRequest) {
	case USB_REQ_SET_ADDRESS:
		if (c->bRequestType != USB_RECIP_DEVICE || value > 127)
			return -EINVAL;
		udc->new_addr = value;
		usb_gadget_set_state(&udc->gadget, value ? USB_STATE_ADDRESS : USB_STATE_DEFAULT);
		ep0_status(udc, true);
		return 0;
	case USB_REQ_GET_STATUS:
		if (c->bRequestType == (USB_DIR_IN | USB_RECIP_ENDPOINT)) {
			ep = find_ep(udc, index);
			if (!ep)
				return -EINVAL;
			answer[0] = ep->halted;
		} else if (c->bRequestType == (USB_DIR_IN | USB_RECIP_DEVICE)) {
			answer[0] = udc->gadget.is_selfpowered;
		} else if (c->bRequestType != (USB_DIR_IN | USB_RECIP_INTERFACE)) {
			return -EINVAL;
		}
		memcpy_toio(ep_buf(udc, 0), answer, 2);
		udc->ep0 = ANSWER;
		buf_arm(udc, 0, BC_FULL | BC_PID1 | min_t(u32, 2, le16_to_cpu(c->wLength)));
		return 0;
	case USB_REQ_CLEAR_FEATURE:
	case USB_REQ_SET_FEATURE:
		if (c->bRequestType != USB_RECIP_ENDPOINT || value != USB_ENDPOINT_HALT)
			return 1;
		ep = find_ep(udc, index);
		if (!ep)
			return -EINVAL;
		if (ep->i > 1 && !(c->bRequest == USB_REQ_CLEAR_FEATURE && ep->wedged))
			ep_halt(udc, ep, c->bRequest == USB_REQ_SET_FEATURE);
		ep0_status(udc, true);
		return 0;
	}
	return 1;
}

static void setup_irq(struct rp_udc *udc)
{
	struct usb_ctrlrequest c;
	int ret;

	/* 前の設定が途中でも、新しい設定が来たら、そちらに移る */
	writel(ST_SETUP, udc->reg + SIE_STATUS + ALIAS_CLR);
	udc->ep0 = IDLE;
	udc->new_addr = 0;
	ep_flush(udc, &udc->ep[0], -ESHUTDOWN);
	memcpy_fromio(&c, udc->mem, sizeof(c));
	udc->ep[0].pid = BC_PID1;		/* 設定の後の最初のパケットは、いつも DATA1 */
	udc->ep[0].halted = false;

	ret = own_setup(udc, &c);
	if (ret > 0) {
		udc->ep0 = !c.wLength ? STATUS_IN : c.bRequestType & USB_DIR_IN ? DATA_IN : DATA_OUT;
		ret = -EOPNOTSUPP;
		if (udc->driver) {
			spin_unlock(&udc->lock);
			ret = udc->driver->setup(&udc->gadget, &c);
			spin_lock(&udc->lock);
		}
	}
	if (ret < 0)
		ep0_stall(udc);
}

static irqreturn_t rp_irq(int irq, void *dev)
{
	struct rp_udc *udc = dev;
	u32 st, b;
	int i;

	spin_lock(&udc->lock);
	st = readl(udc->reg + INTS);
	if (st & INT_RESET) {
		writel(ST_RESET, udc->reg + SIE_STATUS + ALIAS_CLR);
		writel(0, udc->reg + ADDR);
		udc->ep0 = IDLE;
		udc->new_addr = 0;
		ep_flush(udc, &udc->ep[0], -ESHUTDOWN);
		udc->gadget.speed = USB_SPEED_FULL;
		if (udc->driver) {
			spin_unlock(&udc->lock);
			usb_gadget_udc_reset(&udc->gadget, udc->driver);
			spin_lock(&udc->lock);
		}
	}
	/* 終わったパケットを先に片付ける。次の設定が続けて来ていることがあるため */
	b = readl(udc->reg + BUFF_STATUS);
	writel(b, udc->reg + BUFF_STATUS + ALIAS_CLR);
	for (i = 0; b >> i; i++) {
		if (!(b >> i & 1))
			continue;
		if (i < 2)
			ep0_irq(udc, i);
		else
			ep_irq(udc, &udc->ep[i]);
	}
	if (st & INT_SETUP)
		setup_irq(udc);
	if (st & (INT_SUSPEND | INT_RESUME)) {
		writel(ST_SUSPENDED | ST_RESUME, udc->reg + SIE_STATUS + ALIAS_CLR);
		if (udc->driver && udc->gadget.speed != USB_SPEED_UNKNOWN) {
			void (*f)(struct usb_gadget *) = st & INT_RESUME ? udc->driver->resume : udc->driver->suspend;

			spin_unlock(&udc->lock);
			if (f)
				f(&udc->gadget);
			spin_lock(&udc->lock);
		}
	}
	spin_unlock(&udc->lock);
	return st ? IRQ_HANDLED : IRQ_NONE;
}

/* ---- gadget から呼ばれる関数 */

static int rp_enable(struct usb_ep *_ep, const struct usb_endpoint_descriptor *d)
{
	struct rp_ep *ep = to_ep(_ep);
	struct rp_udc *udc = ep_udc(ep);
	unsigned long flags;

	if (ep->i < 2 || usb_endpoint_maxp(d) > MPS || usb_endpoint_xfer_isoc(d) ||
	    !!usb_endpoint_dir_in(d) != is_in(ep))
		return -EINVAL;
	spin_lock_irqsave(&udc->lock, flags);
	ep->ep.desc = d;
	ep->ep.maxpacket = usb_endpoint_maxp(d);
	ep->pid = 0;
	ep->busy = ep->halted = ep->wedged = false;
	ep->on = true;
	writel(0, udc->mem + BUF_CTRL(ep->i));
	writel(EP_ENABLE | EP_INT_1BUF | usb_endpoint_type(d) << 26 | EP_BUF(ep->i),
	       udc->mem + EP_CTRL(ep->i));
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static int rp_disable(struct usb_ep *_ep)
{
	struct rp_ep *ep = to_ep(_ep);
	struct rp_udc *udc = ep_udc(ep);
	unsigned long flags;

	spin_lock_irqsave(&udc->lock, flags);
	ep->on = false;
	ep_flush(udc, ep, -ESHUTDOWN);
	writel(0, udc->mem + EP_CTRL(ep->i));
	ep->ep.desc = NULL;
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static struct usb_request *rp_alloc(struct usb_ep *_ep, gfp_t gfp)
{
	struct rp_req *r = kzalloc(sizeof(*r), gfp);

	if (!r)
		return NULL;
	INIT_LIST_HEAD(&r->list);
	return &r->req;
}

static void rp_free(struct usb_ep *_ep, struct usb_request *req)
{
	kfree(to_req(req));
}

static int rp_queue(struct usb_ep *_ep, struct usb_request *req, gfp_t gfp)
{
	struct rp_ep *ep = to_ep(_ep);
	struct rp_udc *udc = ep_udc(ep);
	struct rp_req *r = to_req(req);
	unsigned long flags;
	int ret = 0;

	spin_lock_irqsave(&udc->lock, flags);
	req->actual = 0;
	req->status = -EINPROGRESS;
	if (ep->i > 1) {
		if (ep->on) {
			list_add_tail(&r->list, &ep->queue);
			ep_start(udc, ep, ep->i);
		} else {
			ret = -ESHUTDOWN;
		}
	} else if (udc->ep0 == IDLE || !list_empty(&ep->queue)) {
		ret = -ESHUTDOWN;		/* その設定は、もう終わったか、取り消された */
	} else {
		list_add_tail(&r->list, &ep->queue);
		if (udc->ep0 == STATUS_IN)
			ep0_status(udc, true);
		else
			ep_start(udc, ep, udc->ep0 == DATA_OUT);
	}
	spin_unlock_irqrestore(&udc->lock, flags);
	return ret;
}

static int rp_dequeue(struct usb_ep *_ep, struct usb_request *req)
{
	struct rp_ep *ep = to_ep(_ep);
	struct rp_udc *udc = ep_udc(ep);
	unsigned long flags;
	struct rp_req *r;
	int ret = -EINVAL;

	spin_lock_irqsave(&udc->lock, flags);
	list_for_each_entry(r, &ep->queue, list) {
		if (&r->req != req)
			continue;
		if (ep->i < 2) {
			ep_flush(udc, ep, -ECONNRESET);
		} else {
			if (ep->busy && list_is_first(&r->list, &ep->queue)) {
				if (readl(udc->mem + BUF_CTRL(ep->i)) & BC_AVAIL)
					ep->pid ^= BC_PID1;	/* 送受信しなかったパケットの分を戻す */
				buf_abort(udc, ep->i);
				ep->busy = false;
			}
			req_done(udc, ep, r, -ECONNRESET);
			ep_start(udc, ep, ep->i);
		}
		ret = 0;
		break;
	}
	spin_unlock_irqrestore(&udc->lock, flags);
	return ret;
}

static int rp_halt(struct usb_ep *_ep, int on, bool wedge)
{
	struct rp_ep *ep = to_ep(_ep);
	struct rp_udc *udc = ep_udc(ep);
	unsigned long flags;
	int ret = 0;

	spin_lock_irqsave(&udc->lock, flags);
	if (ep->i < 2) {
		if (on)
			ep0_stall(udc);
	} else if (on && !list_empty(&ep->queue)) {
		ret = -EAGAIN;
	} else {
		ep_halt(udc, ep, on);
		ep->wedged = wedge;
	}
	spin_unlock_irqrestore(&udc->lock, flags);
	return ret;
}

static int rp_set_halt(struct usb_ep *ep, int on) { return rp_halt(ep, on, false); }
static int rp_set_wedge(struct usb_ep *ep) { return rp_halt(ep, 1, true); }

static int ep0_enable(struct usb_ep *ep, const struct usb_endpoint_descriptor *d) { return -EINVAL; }
static int ep0_disable(struct usb_ep *ep) { return -EINVAL; }

static const struct usb_ep_ops ep0_ops = {
	.enable = ep0_enable, .disable = ep0_disable, .alloc_request = rp_alloc, .free_request = rp_free,
	.queue = rp_queue, .dequeue = rp_dequeue, .set_halt = rp_set_halt,
};

static const struct usb_ep_ops ep_ops = {
	.enable = rp_enable, .disable = rp_disable, .alloc_request = rp_alloc, .free_request = rp_free,
	.queue = rp_queue, .dequeue = rp_dequeue, .set_halt = rp_set_halt, .set_wedge = rp_set_wedge,
};

static int rp_get_frame(struct usb_gadget *g) { return readl(to_udc(g)->reg + SOF_RD) & 0x7ff; }

static int rp_wakeup(struct usb_gadget *g)
{
	writel(SIE_RESUME, to_udc(g)->reg + SIE_CTRL + ALIAS_SET);
	return 0;
}

static int rp_selfpowered(struct usb_gadget *g, int on)
{
	g->is_selfpowered = !!on;
	return 0;
}

/* D+ を引き上げると、PC が気づく */
static int rp_pullup(struct usb_gadget *g, int on)
{
	writel(SIE_PULLUP, to_udc(g)->reg + SIE_CTRL + (on ? ALIAS_SET : ALIAS_CLR));
	return 0;
}

static int rp_start(struct usb_gadget *g, struct usb_gadget_driver *driver)
{
	struct rp_udc *udc = to_udc(g);

	udc->driver = driver;
	writel(INT_SETUP | INT_RESUME | INT_SUSPEND | INT_RESET | INT_BUFF, udc->reg + INTE);
	return 0;
}

static int rp_stop(struct usb_gadget *g)
{
	struct rp_udc *udc = to_udc(g);
	unsigned long flags;

	spin_lock_irqsave(&udc->lock, flags);
	writel(0, udc->reg + INTE);
	udc->driver = NULL;
	g->speed = USB_SPEED_UNKNOWN;
	ep_flush(udc, &udc->ep[0], -ESHUTDOWN);
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static const struct usb_gadget_ops rp_ops = {
	.get_frame = rp_get_frame, .wakeup = rp_wakeup, .set_selfpowered = rp_selfpowered,
	.pullup = rp_pullup, .udc_start = rp_start, .udc_stop = rp_stop,
};

static int rp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rp_udc *udc;
	int i, irq, ret;

	udc = devm_kzalloc(dev, sizeof(*udc), GFP_KERNEL);
	if (!udc)
		return -ENOMEM;
	spin_lock_init(&udc->lock);
	udc->mem = devm_platform_ioremap_resource(pdev, 0);
	udc->reg = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(udc->mem) || IS_ERR(udc->reg))
		return -ENODEV;
	/* RESETS は、ほかのドライバーも使うので、番地だけをもらう */
	udc->resets = (void __iomem *)platform_get_resource(pdev, IORESOURCE_MEM, 2)->start;

	writel(RESET_USB, udc->resets + ALIAS_SET);
	udelay(10);
	writel(RESET_USB, udc->resets + ALIAS_CLR);
	for (i = 0; i < 1000 && !(readl(udc->resets + RESET_DONE) & RESET_USB); i++)
		udelay(1);
	memset_io(udc->mem, 0, 4096);
	writel(9, udc->reg + MUXING);		/* 中の送受信の回路につなぐ */
	writel(0xc, udc->reg + PWR);
	writel(1, udc->reg + MAIN_CTRL);	/* 動かす。RP2350 では、PHY_ISO (bit 2) も消す */
	writel(SIE_EP0_INT, udc->reg + SIE_CTRL);

	udc->gadget.ops = &rp_ops;
	udc->gadget.name = "rp2350-usb";
	udc->gadget.max_speed = USB_SPEED_FULL;
	udc->gadget.speed = USB_SPEED_UNKNOWN;
	udc->gadget.ep0 = &udc->ep[0].ep;
	INIT_LIST_HEAD(&udc->gadget.ep_list);
	for (i = 0; i < NEP * 2; i++) {
		struct rp_ep *ep = &udc->ep[i];

		if (i == 1)
			continue;
		ep->i = i;
		INIT_LIST_HEAD(&ep->queue);
		ep->ep.name = ep->name;
		usb_ep_set_maxpacket_limit(&ep->ep, MPS);
		if (!i) {
			strscpy(ep->name, "ep0");
			ep->ep.ops = &ep0_ops;
			ep->ep.caps.type_control = true;
			ep->ep.caps.dir_in = ep->ep.caps.dir_out = true;
			continue;
		}
		snprintf(ep->name, sizeof(ep->name), "ep%d%s", i / 2, i & 1 ? "out" : "in");
		ep->ep.ops = &ep_ops;
		ep->ep.caps.type_bulk = ep->ep.caps.type_int = true;
		ep->ep.caps.dir_in = !(i & 1);
		ep->ep.caps.dir_out = i & 1;
		list_add_tail(&ep->ep.ep_list, &udc->gadget.ep_list);
	}

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	ret = devm_request_irq(dev, irq, rp_irq, 0, "usb", udc);
	return ret ? ret : usb_add_gadget_udc(dev, &udc->gadget);
}

static const struct of_device_id rp_match[] = {
	{ .compatible = "raspberrypi,rp2350-usb" },
	{ }
};

static struct platform_driver rp_driver = {
	.probe = rp_probe,
	.driver = { .name = "rp2350-usb", .of_match_table = rp_match, .suppress_bind_attrs = true },
};
builtin_platform_driver(rp_driver);
