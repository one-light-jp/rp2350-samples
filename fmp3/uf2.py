# fmp.bin を、Pico 2 にコピーできる UF2 にする。使い方: python3 uf2.py fmp.bin fmp.uf2
import struct, sys
data = open(sys.argv[1], 'rb').read()
n = (len(data) + 255) // 256
with open(sys.argv[2], 'wb') as f:
    for i in range(n):
        f.write(struct.pack('<8I', 0x0A324655, 0x9E5D5157, 0x2000, 0x10000000 + i * 256, 256, i, n, 0xE48BFF59)   # 0xE48BFF59 は、RP2350 の Arm 用の印
                + data[i * 256:i * 256 + 256].ljust(476, b'\0') + struct.pack('<I', 0x0AB16F30))
