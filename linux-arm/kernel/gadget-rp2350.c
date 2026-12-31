// SPDX-License-Identifier: GPL-2.0
// PC から見える形: シリアルの端末 (CDC ACM) と、USB の LAN (CDC NCM) の複合デバイス
#include <linux/etherdevice.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/usb/composite.h>

#include "u_ether.h"
#include "u_ncm.h"
#include "u_serial.h"

#define CHIP_ID		0x40130000		/* OTP。チップごとに違う 64 ビットの番号 */

static struct usb_device_descriptor dev_desc = {
	.bLength = sizeof(dev_desc),
	.bDescriptorType = USB_DT_DEVICE,
	.bDeviceClass = USB_CLASS_MISC,		/* この 3 つで「いくつかの機能がある」と伝える */
	.bDeviceSubClass = 2,
	.bDeviceProtocol = 1,
	.idVendor = cpu_to_le16(0x1d6b),	/* Linux の試験用の番号。製品には使わない */
	.idProduct = cpu_to_le16(0x0104),
	.bNumConfigurations = 1,
};

static char serial[17];
static struct usb_string str[] = {
	{ .s = "RP2350B board" }, { .s = "Linux on RP2350 (serial + LAN)" }, { .s = serial }, { }
};
static struct usb_gadget_strings str_en = { .language = 0x0409, .strings = str };
static struct usb_gadget_strings *strs[] = { &str_en, NULL };

static struct usb_function_instance *inst[2];
static struct usb_function *func[2];
static struct usb_configuration conf = {
	.label = "serial + LAN", .bConfigurationValue = 1,
	.bmAttributes = USB_CONFIG_ATT_ONE, .MaxPower = 500,
};

static void put_all(void)
{
	int i;

	for (i = 0; i < 2; i++) {
		if (!IS_ERR_OR_NULL(func[i]))
			usb_put_function(func[i]);
		if (!IS_ERR_OR_NULL(inst[i]))
			usb_put_function_instance(inst[i]);
		func[i] = NULL;
		inst[i] = NULL;
	}
}

static int do_config(struct usb_configuration *c)
{
	int i, ret;

	for (i = 0; i < 2; i++) {
		func[i] = usb_get_function(inst[i]);
		if (IS_ERR(func[i]))
			return PTR_ERR(func[i]);
		ret = usb_add_function(c, func[i]);
		if (ret)
			return ret;
	}
	return 0;
}

static int do_bind(struct usb_composite_dev *cdev)
{
	static const char *const name[] = { "acm", "ncm" };
	struct f_ncm_opts *ncm;
	struct net_device *net;
	u8 mac[ETH_ALEN];
	char s[20];
	u32 id[2];
	int i, ret;

	id[0] = readl((void __iomem *)CHIP_ID);
	id[1] = readl((void __iomem *)(CHIP_ID + 4));
	snprintf(serial, sizeof(serial), "%08X%08X", id[1], id[0]);

	for (i = 0; i < 2; i++) {
		inst[i] = usb_get_function_instance(name[i]);
		if (IS_ERR(inst[i])) {
			ret = PTR_ERR(inst[i]);
			goto fail;
		}
	}
	/* 番号を毎回同じにする。変わると、Windows がつなぐたびに新しいネットワークとして覚える */
	ncm = container_of(inst[1], struct f_ncm_opts, func_inst);
	net = ncm->net;
	put_unaligned_le32(id[0] ^ id[1], mac + 2);
	mac[1] = id[1] >> 8;
	mac[0] = 0x02;
	snprintf(s, sizeof(s), "%pM", mac);
	gether_set_dev_addr(net, s);
	mac[0] = 0x06;
	snprintf(s, sizeof(s), "%pM", mac);
	gether_set_host_addr(net, s);

	ret = usb_string_ids_tab(cdev, str);
	if (ret < 0)
		goto fail;
	dev_desc.iManufacturer = str[0].id;
	dev_desc.iProduct = str[1].id;
	dev_desc.iSerialNumber = str[2].id;

	/* Windows に「中に入っている NCM のドライバーを使ってよい」と伝える */
	memcpy(ncm->ncm_os_desc.ext_compat_id, "WINNCM", 6);
	cdev->use_os_string = true;
	cdev->b_vendor_code = 0xcd;
	for (i = 0; i < 7; i++)
		put_unaligned_le16("MSFT100"[i], cdev->qw_sign + i * 2);
	cdev->os_desc_config = &conf;

	ret = usb_add_config(cdev, &conf, do_config);
	if (!ret)
		return 0;
fail:
	put_all();
	return ret;
}

static int do_unbind(struct usb_composite_dev *cdev)
{
	put_all();
	return 0;
}

static struct usb_composite_driver rp_gadget = {
	.name = "rp2350-gadget", .dev = &dev_desc, .strings = strs, .max_speed = USB_SPEED_FULL,
	.bind = do_bind, .unbind = do_unbind,
};
module_usb_composite_driver(rp_gadget);
MODULE_DESCRIPTION("RP2350 USB serial + LAN");
MODULE_LICENSE("GPL");
