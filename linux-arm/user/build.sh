#!/bin/bash
# BusyBox と、そのためのコンパイラーを作る。使い方: user/build.sh <buildroot のフォルダー> <作業フォルダー>
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
H=$(cd "$(dirname "$0")/.." && pwd); BR=$(realpath "$1"); mkdir -p "$2"; W=$(realpath "$2")
mkdir -p "$W/br/user"; for f in buildroot busybox uclibc; do tr -d '\r' < "$H/user/$f.config" | sed "s|@HERE@|$W/br|" > "$W/br/user/$f.config"; done
make -s -C "$BR" O="$W/user" BR2_DEFCONFIG="$W/br/user/buildroot.config" defconfig
grep '=' "$W/br/user/buildroot.config" | while read -r l; do grep -qxF "$l" "$W/user/.config" || echo "入らなかった設定: $l"; done
make -C "$W/user" BR2_JLEVEL="$(nproc)" busybox
tr -d '\r' < "$H/user/init.c" > "$W/init.c"; "$W/user/host/bin/arm-linux-gcc" -Os -s -static -Wl,-no-pie -ffunction-sections -Wl,--gc-sections -o "$W/init.elf" "$W/init.c"
