#!/bin/sh
# src/ の C のプログラムをコンパイルして、/root に入れる。
# MMU がないので、どの番地に置かれても動く形 (-fPIC、bFLT) にする。-s はスタックの大きさ (バイト)
set -e
SRC="$BR2_EXTERNAL_RPI_PICO2_PATH/board/onelight/rp2350b/src"
for c in "$SRC"/*.c; do
	out="$TARGET_DIR/root/$(basename "$c" .c)"
	"$HOST_DIR"/bin/riscv32-buildroot-linux-uclibc-gcc -Os -fPIC -static -Wl,-elf2flt="-r -s16384" -o "$out" "$c"
	rm -f "$out.gdb"
done

# 動かすときに要る連続したメモリーが 512 KB を超えないか (超えると 1 MB のかたまりが要り、確保に失敗しやすい)
"$HOST_DIR"/bin/riscv32-buildroot-linux-uclibc-flthdr -p "$TARGET_DIR/bin/busybox" | awk '
	/BSS End/ { b = $3 } /Stack Size/ { s = $3 }
	function hex(h,  i, n) { h = tolower(substr(h, 3)); for (i = 1; i <= length(h); i++) n = n * 16 + index("0123456789abcdef", substr(h, i, 1)) - 1; return n }
	END { n = hex(b) + hex(s); printf "BusyBox: 1 つ動かすのに %d KB\n", n / 1024; if (n > 500 * 1024) { print "大きすぎる"; exit 1 } }'
