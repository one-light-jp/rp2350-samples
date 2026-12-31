#!/bin/bash
# RP2350Bボード用の BusyBox。user/build.sh が済んだ作業フォルダーで、コンパイラーを使い回して作る
#   user/busybox-rp2350b.sh <作業フォルダー>
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
H=$(cd "$(dirname "$0")/.." && pwd); W=$(realpath "$1"); cd "$W"; S=$(ls -d user/build/busybox-1*); rm -rf bb; cp -r "$S" bb; cd bb
tr -d '\r' < "$H/user/busybox-rp2350b.config" > ../bbadd
grep -oE '^(# )?CONFIG_[A-Z0-9_]+' ../bbadd | sed 's/^# //' | while read -r k; do sed -i -E "/^(# )?$k[= ]/d" .config; done; cat ../bbadd >> .config
M="make -s ARCH=arm CROSS_COMPILE=$W/user/host/bin/arm-linux-"
yes "" 2>/dev/null | $M oldconfig > /dev/null || true
grep '=' ../bbadd | while read -r l; do grep -qxF "$l" .config || echo "入らなかった設定: $l"; done
$M clean; $M -j"$(nproc)" busybox busybox.links
