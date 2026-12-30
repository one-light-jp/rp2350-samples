#!/usr/bin/env python3
"""もとの pi-pico2-linux のファイルを読み、RP2350Bボード用に変える。

もとのファイルは、ここには入れていない。取得した git の中から読むので、何度実行しても同じ結果になる。
想定と違う中身だったら、何も書かずに止まる (ba819a8 で確かめた)。
"""
import os, re, subprocess, sys

T = sys.argv[1]
OLD, NEW = 'board/raspberrypi/raspberrypi-pico2/', 'board/onelight/rp2350b/'
out = {}


def original(path):
    return subprocess.run(['git', '-C', T, 'show', 'HEAD:' + path], check=True, capture_output=True).stdout.decode()


def change(text, pattern, new, count=1):
    text, n = re.subn(pattern, lambda m: new, text, flags=re.M)
    if n != count:
        sys.exit(f'もとのファイルが想定と違います ({pattern!r} が {n} か所)。ba819a8 を取得したか確かめてください')
    return text


# 1. 構築の設定: defconfig.add にある項目を、もとの設定から外して、後ろに付ける
add = open(os.path.join(T, NEW, 'defconfig.add'), encoding='utf-8').read()
keys = set(re.findall(r'^(BR2_\w+)=', add, re.M))
base = [l for l in original('configs/raspberrypi-pico2_defconfig').splitlines() if l.split('=')[0] not in keys]
out['configs/rp2350b-board_defconfig'] = '\n'.join(base) + '\n\n' + add

# 2. デバイスツリー: rp2350b-board.dts から読み込めるように、名前を変えて置く
out[NEW + 'dts/sifive/raspberrypi-pico2.dtsi'] = original(OLD + 'dts/sifive/raspberrypi-pico2.dts')

# 3. フラッシュの中の並び: デバイスツリーの名前と、ファイルの置き場所の大きさ (16 MB の最後まで)
g = original(OLD + 'genimage.cfg')
g = change(g, r'image = "raspberrypi-pico2\.dtb"', 'image = "rp2350b-board.dtb"')
g = change(g, r'size = 2M', 'size = 10M')
out[NEW + 'genimage.cfg'] = g

# 4. ブートローダー: PSRAM の CS を GPIO47 に変え、LED とボタンのピンを用意する
MAIN = 'package/pico2-bootloader/bootloader/src/main.c'
c = original(MAIN)
c = change(c, r'^.*\bLED_PIN\b.*\n', '', 5)          # もとのボードの LED は使わない
c = change(c, r'^#define RP2350_XIP_CSI_PIN\s+19$', '#define RP2350_XIP_CSI_PIN\t47')
c = change(c, r'^\tuart_init\(\);\n', '''\tuart_init();

	/* RP2350B board: Linux does not set the pads, so prepare them here */
	set_config(6, PADS_CLEAR);		/* green LED */
	set_pinfunc(6, GPIO_FUNC_SIO);
	set_config(7, PADS_CLEAR);		/* red LED */
	set_pinfunc(7, GPIO_FUNC_SIO);
	set_config(16, PADS_IE | PADS_PUE);	/* button */
	set_pinfunc(16, GPIO_FUNC_SIO);
''')
out[MAIN] = c

for path, text in out.items():
    p = os.path.join(T, path)
    if not os.path.exists(p) or open(p, encoding='utf-8').read() != text:
        with open(p, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print('作成:', path)
