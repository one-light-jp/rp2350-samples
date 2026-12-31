#!/bin/bash
# RP2350Bボード用の MicroPython。user/build.sh が済んだ作業フォルダーで、コンパイラーを使い回して作る
#   user/micropython.sh <micropython-1.22.2.tar.xz> <作業フォルダー>      できる物: <作業フォルダー>/micropython
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
H=$(cd "$(dirname "$0")" && pwd); T=$(realpath "$1"); cd "$2"; W=$PWD; V=micropython-1.22.2
[ -d $V ] || tar xf "$T" $V/{py,extmod,shared,ports/unix,mpy-cross,tools,lib,drivers}
mkdir -p $V/ports/unix/variants/rp2350b; for f in "$H"/micropython/*; do tr -d '\r' < "$f" > $V/ports/unix/variants/rp2350b/"$(basename "$f")"; done
# ヒープは、続いた 1 つの場所が要る。1 MB ちょうどだと、管理用の分がはみ出して 2 MB の場所を取ろうとするので、960 KB にする。
# 取れなければ、小さくして試す。もとは確かめずに 0 番地へ書き、Linux ごと止まる
M=$V/ports/unix/main.c
if ! grep -q 'no memory for heap' $M; then
  sed -i 's/^long heap_size = 1024 \* 1024 \* .*/long heap_size = 960 * 1024;/' $M
  sed -i 's/^    char \*heap = malloc(heap_size);$/    long want = heap_size; char *heap;\n    while (!(heap = malloc(heap_size)) \&\& heap_size > 128 * 1024) heap_size = heap_size \/ 4 * 3;\n    if (!heap) { fprintf(stderr, "no memory for heap\\n"); return 1; }\n    if (heap_size < want) fprintf(stderr, "heap: %ld KB\\n", heap_size >> 10);/' $M
fi
grep -q 'no memory for heap' $M; grep -q '960 \* 1024' $M
rm -rf $V/ports/unix/build-rp2350b            # 設定を変えたとき、前の物が残っていると失敗する
make -s -C $V/mpy-cross -j"$(nproc)"
make -s -C $V/ports/unix -j"$(nproc)" VARIANT=rp2350b CROSS_COMPILE="$W/user/host/bin/arm-linux-" STRIP="$W/user/host/bin/arm-linux-strip" CWARN= \
  LDFLAGS_EXTRA="-static -Wl,-no-pie"
cp $V/ports/unix/build-rp2350b/micropython .
"$W/user/host/bin/arm-linux-size" micropython
