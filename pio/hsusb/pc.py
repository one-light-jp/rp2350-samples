# PC 側。LED を 3 回点滅させ、送る速さと受ける速さを測る
# 準備: pip install ftd2xx numpy
import struct, time
import ftd2xx, numpy as np

SIZE = 64 * 1024 * 1024                 # 測るときに送る量

dev = ftd2xx.open(0)
dev.setTimeouts(5000, 5000)
dev.setLatencyTimer(1)                  # 短い返事を、1 ミリ秒で受け取る
dev.setUSBParameters(65536, 65536)      # 64 KB ずつまとめて運ぶ
dev.purge(3)                            # 前の残りを捨てる

def read(n):
    data = bytearray()
    while len(data) < n:
        part = dev.read(min(n - len(data), 1 << 20))
        if not part:
            raise SystemExit(f"{n} バイトのうち {len(data)} バイトで止まりました")
        data += part
    return data

def command(op, arg=0):
    dev.write(struct.pack("<II", ord(op), arg))

def ask(op, arg=0):
    command(op, arg)
    got, value = struct.unpack("<II", read(8))
    if got != ord(op):
        raise SystemExit("返事が違います。配線と EEPROM の設定を確かめてください")
    return value

for i in range(6):
    ask("L", 1 - i % 2)
    time.sleep(0.25)

want = np.arange(SIZE // 4, dtype="<u4")
for div in (4, 2, 1):                   # 遅いほうから試す
    ask("D", div)
    t = time.perf_counter()
    command("R", SIZE)
    data = read(SIZE)
    up = SIZE / (time.perf_counter() - t) / 1e6
    bad_up = np.count_nonzero(np.frombuffer(data, "<u4") != want)
    t = time.perf_counter()
    command("W", SIZE)
    for part in np.split(want, 64):     # 1 MB ずつ送る
        dev.write(part.tobytes())
    _, bad_down = struct.unpack("<II", read(8))
    down = SIZE / (time.perf_counter() - t) / 1e6
    print(f"SCLK {25 / div:5.2f} MHz  ボード → PC {up:5.1f} MB/s (誤り {bad_up})"
          f"  PC → ボード {down:5.1f} MB/s (誤り {bad_down})")
    if bad_up or bad_down:
        ask("D", 4)                     # 誤りが出たら、遅い設定に戻して終わる
        break
