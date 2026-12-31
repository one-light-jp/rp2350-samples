# 生の機械語に bFLT (MMU なしの Linux が読める形) の先頭を付ける
import struct, sys
code = open(sys.argv[1], 'rb').read(); code += bytes(-len(code) % 4)
n = 64 + len(code)
# rev, 入口, データの始まり, データの終わり, BSS の終わり, スタック, 再配置, 個数, フラグ (RAM に置く)
h = b'bFLT' + struct.pack('>9I', 4, 64 + 1, n, n, n, 2048, n, 0, 1) 
open(sys.argv[2], 'wb').write(h.ljust(64, b'\0') + code)
