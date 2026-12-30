#!/bin/bash
# tree/ のファイルを pi-pico2-linux に入れ、もとのファイルから RP2350Bボード用の設定を作る
set -e
H=$(cd "$(dirname "$0")" && pwd); T=${1:-$HOME/rp2350-linux/pi-pico2-linux}
cp -r "$H"/tree/. "$T"/
find "$T"/board/onelight -type f -exec sed -i 's/\r$//' {} +
chmod +x "$T"/board/onelight/rp2350b/*.sh "$T"/board/onelight/rp2350b/rootfs_overlay/root/*.sh
python3 "$H/adapt.py" "$T"
