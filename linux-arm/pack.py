# 起動プログラム、デバイスツリー、カーネル、romfs を、フラッシュに書く 1 つのファイルにまとめる
#   python3 pack.py boot.bin pico2.dtb xipImage rootfs.romfs flash.bin [ボード (pico2 か rp2350b)]
import sys
parts = [open(f, 'rb').read() for f in sys.argv[1:5]]
# それぞれの場所と、romfs の終わり。RP2350Bボードの 0x540000 から後ろは、読み書きできるディスク。
# Pico 2 はフラッシュ 4 MB の、最後の 64 KB の手前まで
at = {'pico2': [0, 0x3f000, 0x40000, 0x180000, 0x3f0000], 'rp2350b': [0, 0x3f000, 0x40000, 0x340000, 0x540000]}[sys.argv[6] if len(sys.argv) > 6 else 'pico2']
out = b''
for p, a, b, name in zip(parts, at, at[1:], ('起動プログラム', 'デバイスツリー', 'カーネル', 'romfs')):
    print(f'{name}: {len(p)} バイト (上限 {b - a})')
    assert len(p) <= b - a, name + 'が大きすぎます'
    out = out.ljust(a, b'\xff') + p
open(sys.argv[5], 'wb').write(out)
