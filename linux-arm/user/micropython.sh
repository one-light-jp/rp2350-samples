#!/bin/bash
# RP2350Bボード用の MicroPython。user/build.sh が済んだ作業フォルダーで、コンパイラーを使い回して作る
#   user/micropython.sh <micropython-1.22.2.tar.xz> <作業フォルダー>      できる物: <作業フォルダー>/micropython
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
H=$(cd "$(dirname "$0")" && pwd); T=$(realpath "$1"); cd "$2"; W=$PWD; V=micropython-1.22.2
[ -d $V ] || tar xf "$T" $V/{py,extmod,shared,ports/unix,mpy-cross,tools,lib,drivers}
mkdir -p $V/ports/unix/variants/rp2350b; for f in "$H"/micropython/*; do tr -d '\r' < "$f" > $V/ports/unix/variants/rp2350b/"$(basename "$f")"; done
# ヒープが取れなかったら、文字を出して終わる。もとは確かめずに 0 番地へ書き、Linux ごと止まる
grep -q 'no memory for heap' $V/ports/unix/main.c || sed -i 's/^    char \*heap = malloc(heap_size);$/&\n    if (!heap) { fprintf(stderr, "no memory for heap\\n"); return 1; }/' $V/ports/unix/main.c
grep -q 'no memory for heap' $V/ports/unix/main.c
make -s -C $V/mpy-cross -j"$(nproc)"
make -s -C $V/ports/unix -j"$(nproc)" VARIANT=rp2350b CROSS_COMPILE="$W/user/host/bin/arm-linux-" STRIP="$W/user/host/bin/arm-linux-strip" CWARN= \
  LDFLAGS_EXTRA="-static -Wl,-no-pie"
cp $V/ports/unix/build-rp2350b/micropython .
"$W/user/host/bin/arm-linux-size" micropython
