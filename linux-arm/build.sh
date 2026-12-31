#!/bin/bash
# Arm 版 Linux のカーネルを作る。使い方: build.sh <linux-6.15.tar.xz> <作業フォルダー>
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin ARCH=arm CROSS_COMPILE=arm-none-eabi-
H=$(cd "$(dirname "$0")" && pwd); TAR=$(realpath "$1"); mkdir -p "$2"; cd "$2"; W=$PWD
if [ ! -d linux-6.15 ]; then
  tar xf "$TAR"
  echo 'obj-$(CONFIG_ARCH_RP2350)	+= timer-rp2350.o' >> linux-6.15/drivers/clocksource/Makefile
  sed -i '0,/^config ARCH_MMAP_RND_BITS_MIN/s//config ARCH_RP2350\n\tbool "Raspberry Pi RP2350 (Cortex-M33)"\n\tdepends on ARM_SINGLE_ARMV7M\n\tselect ARM_AMBA\n\tselect CLKSRC_MMIO\n\tselect TIMER_OF\n\n&/' linux-6.15/arch/arm/Kconfig
  grep -q '^config ARCH_RP2350' linux-6.15/arch/arm/Kconfig
  (cd linux-6.15 && tr -d '\r' < "$H/kernel/shrink.sh" | bash)
fi
tr -d '\r' < "$H/kernel/timer-rp2350.c" > t.c; cmp -s t.c linux-6.15/drivers/clocksource/timer-rp2350.c || cp t.c linux-6.15/drivers/clocksource/timer-rp2350.c
arm-none-eabi-gcc -c "$H/init/init.S" -o init.o; arm-none-eabi-objcopy -O binary init.o init.bin; python3 "$H/init/mkinit.py" init.bin init
printf 'dir /dev 755 0 0\nnod /dev/console 600 0 0 c 5 1\nfile /init %s/init 755 0 0\n' "$W" > initramfs.txt
tr -d '\r' < "$H/kernel/pico2.config" > config; echo "CONFIG_INITRAMFS_SOURCE=\"$W/initramfs.txt\"" >> config
make -s -C linux-6.15 KCONFIG_ALLCONFIG="$W/config" allnoconfig
grep '^CONFIG_' config | while read -r l; do grep -qxF "$l" linux-6.15/.config || echo "入らなかった設定: $l"; done
make -s -C linux-6.15 -j"$(nproc)" xipImage
cp linux-6.15/arch/arm/boot/xipImage .
dtc -q -O dtb -o pico2.dtb "$H/kernel/pico2.dts"
arm-none-eabi-size linux-6.15/vmlinux; ls -l xipImage pico2.dtb init
