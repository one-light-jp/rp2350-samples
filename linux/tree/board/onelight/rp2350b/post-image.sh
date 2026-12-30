#!/bin/sh
# 書き込み用イメージ (bin と uf2) を作る
set -e
DIR="$BR2_EXTERNAL_RPI_PICO2_PATH/board/onelight/rp2350b"
support/scripts/genimage.sh -c "$DIR/genimage.cfg"
python3 "$DIR/bin2uf2.py" "$BINARIES_DIR"
