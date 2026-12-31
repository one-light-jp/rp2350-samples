#!/bin/bash
# Arm 版 Linux のカーネルを作る。使い方: build.sh <linux-6.15.tar.xz> <作業フォルダー> [pico2 か rp2350b]
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin ARCH=arm CROSS_COMPILE=arm-none-eabi-
H=$(cd "$(dirname "$0")" && pwd); TAR=$(realpath "$1"); B=${3:-pico2}; mkdir -p "$2"; cd "$2"; W=$PWD
if [ ! -d linux-6.15 ]; then
  tar xf "$TAR"
  echo 'obj-$(CONFIG_ARCH_RP2350)	+= timer-rp2350.o' >> linux-6.15/drivers/clocksource/Makefile
  sed -i '0,/^config ARCH_MMAP_RND_BITS_MIN/s//config ARCH_RP2350\n\tbool "Raspberry Pi RP2350 (Cortex-M33)"\n\tdepends on ARM_SINGLE_ARMV7M\n\tselect ARM_AMBA\n\tselect CLKSRC_MMIO\n\tselect TIMER_OF\n\n&/' linux-6.15/arch/arm/Kconfig
  grep -q '^config ARCH_RP2350' linux-6.15/arch/arm/Kconfig
fi
if ! grep -q MTD_RP2350 linux-6.15/drivers/mtd/devices/Makefile; then
  echo 'obj-$(CONFIG_MTD_RP2350)	+= mtd-rp2350.o' >> linux-6.15/drivers/mtd/devices/Makefile
  sed -i '0,/^config MTD_SLRAM/s//config MTD_RP2350\n\tbool "RP2350 flash (read and write)"\n\tdepends on ARCH_RP2350\n\n&/' linux-6.15/drivers/mtd/devices/Kconfig
  grep -q '^config MTD_RP2350' linux-6.15/drivers/mtd/devices/Kconfig
fi
[ $B != pico2 ] || (cd linux-6.15 && tr -d '\r' < "$H/kernel/shrink.sh" | bash)      # SRAM に収める変更は、Pico 2 だけ
tr -d '\r' < "$H/kernel/timer-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/clocksource/timer-rp2350.c || cp t.c linux-6.15/drivers/clocksource/timer-rp2350.c
tr -d '\r' < "$H/kernel/mtd-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/mtd/devices/mtd-rp2350.c || cp t.c linux-6.15/drivers/mtd/devices/mtd-rp2350.c
if ! grep -q RP2350_CORE1 linux-6.15/drivers/misc/Makefile; then
  echo 'obj-$(CONFIG_RP2350_CORE1)	+= core1-rp2350.o' >> linux-6.15/drivers/misc/Makefile
  sed -i '0,/^config /s//config RP2350_CORE1\n\tbool "RP2350 core 1"\n\tdepends on ARCH_RP2350\n\n&/' linux-6.15/drivers/misc/Kconfig
fi
tr -d '\r' < "$H/kernel/core1-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/misc/core1-rp2350.c || cp t.c linux-6.15/drivers/misc/core1-rp2350.c
if ! grep -q USB_RP2350 linux-6.15/drivers/usb/gadget/udc/Makefile; then
  echo 'obj-$(CONFIG_USB_RP2350)	+= usb-rp2350.o' >> linux-6.15/drivers/usb/gadget/udc/Makefile
  echo 'obj-$(CONFIG_USB_RP2350_GADGET)	+= gadget-rp2350.o' >> linux-6.15/drivers/usb/gadget/legacy/Makefile
  sed -i '0,/^config USB_AT91/s//config USB_RP2350\n\tbool "RP2350 USB device"\n\tdepends on ARCH_RP2350\n\nconfig USB_RP2350_GADGET\n\tbool "RP2350 USB serial + LAN"\n\tdepends on USB_RP2350 \&\& TTY \&\& NET\n\tselect USB_LIBCOMPOSITE\n\tselect USB_U_SERIAL\n\tselect USB_F_ACM\n\tselect USB_U_ETHER\n\tselect USB_F_NCM\n\tselect CRC32\n\n&/' linux-6.15/drivers/usb/gadget/udc/Kconfig
  grep -q '^config USB_RP2350' linux-6.15/drivers/usb/gadget/udc/Kconfig
fi
tr -d '\r' < "$H/kernel/usb-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/usb/gadget/udc/usb-rp2350.c || cp t.c linux-6.15/drivers/usb/gadget/udc/usb-rp2350.c
tr -d '\r' < "$H/kernel/gadget-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/usb/gadget/legacy/gadget-rp2350.c || cp t.c linux-6.15/drivers/usb/gadget/legacy/gadget-rp2350.c
tr -d '\r' < "$H/kernel/pico2.config" > config
if [ $B != pico2 ]; then                             # 違う所だけを置き換える
  tr -d '\r' < "$H/kernel/$B.config" > add
  grep -oE '^(# )?CONFIG_[A-Z0-9_]+' add | sed 's/^# //' | while read -r k; do sed -i -E "/^(# )?$k[= ]/d" config; done; cat add >> config
fi
make -s -C linux-6.15 KCONFIG_ALLCONFIG="$W/config" allnoconfig
grep '^CONFIG_' config | while read -r l; do grep -qxF "$l" linux-6.15/.config || echo "入らなかった設定: $l"; done
make -s -C linux-6.15 -j"$(nproc)" xipImage
cp linux-6.15/arch/arm/boot/xipImage .
dtc -q -O dtb -o $B.dtb "$H/kernel/$B.dts"
arm-none-eabi-size linux-6.15/vmlinux; ls -l xipImage $B.dtb
