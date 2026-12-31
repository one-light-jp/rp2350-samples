# 起動プログラム、デバイスツリー、カーネルを、フラッシュに書く 1 つのファイルにまとめる
#   python pack.py boot.bin pico2.dtb xipImage flash.bin
import sys
boot, dtb, kernel = (open(f, 'rb').read() for f in sys.argv[1:4])
assert len(boot) <= 0x3f000 and len(dtb) <= 0x1000, '大きすぎます'
out = boot.ljust(0x3f000, b'\xff') + dtb.ljust(0x1000, b'\xff') + kernel
assert len(out) <= 4 << 20, '4 MB に入りません'
open(sys.argv[4], 'wb').write(out); print(len(out), 'バイト')
