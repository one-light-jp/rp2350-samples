#!/usr/bin/env python3
"""flash-image.bin を uf2 にする (picotool なしで作れるように)。

中身がある所だけを入れる: 先頭 (ブートローダー、デバイスツリー、カーネル) と、6 MB からの rootfs。
使い方: bin2uf2.py <images フォルダー>
"""
import os, struct, sys

d = sys.argv[1]
size = lambda n: os.path.getsize(os.path.join(d, n))
img = open(os.path.join(d, "flash-image.bin"), "rb").read()
ROOT = 6 << 20
head = -(-size("bootloader.bin") // 512) * 512 + -(-size("rp2350b-board.dtb") // 512) * 512 + size("Image")
assert head <= ROOT, "カーネルが 6 MB に入らない"
assert size("rootfs.cramfs") <= 10 << 20, "rootfs が 10 MB に入らない"

def pages(start, length):                       # 4 KB 単位にそろえる (フラッシュを消す単位)
    end = min(-(-(start + length) // 4096) * 4096, 16 << 20)
    return range(start, end, 256)

addrs = list(pages(0, head)) + list(pages(ROOT, size("rootfs.cramfs")))
FAMILY = 0xE48BFF5A                             # rp2350-riscv
out = bytearray()
for i, a in enumerate(addrs):
    data = img[a:a + 256].ljust(256, b"\xff").ljust(476, b"\0")
    out += struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, 0x10000000 + a, 256, i, len(addrs), FAMILY)
    out += data + struct.pack("<I", 0x0AB16F30)
open(os.path.join(d, "flash-image.uf2"), "wb").write(out)
print(f"flash-image.uf2: 書き込む量 {len(addrs) * 256 / 1048576:.2f} MB")
