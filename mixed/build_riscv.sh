#!/bin/sh
# riscv.c を変えたときに使う。RISC-V 用の GCC で作り、riscv_bin.h に変える
# 使い方: CROSS=riscv32-unknown-elf- ./build_riscv.sh
set -e
cd "$(dirname "$0")"
CROSS=${CROSS:-riscv32-unknown-elf-}
T=$(mktemp -d)
"${CROSS}gcc" -O2 -Wall -march=rv32imac_zicsr_zifencei_zba_zbb_zbs -mabi=ilp32 -ffreestanding -nostdlib -static -fno-pic -no-pie -T riscv.ld -o "$T/rv.elf" riscv.c -lgcc
"${CROSS}objcopy" -O binary "$T/rv.elf" "$T/rv.bin"
"${CROSS}size" "$T/rv.elf"
{
	echo "// build_riscv.sh が作るファイル。中身は riscv.c を RISC-V 用に変換した物"
	echo "static const unsigned char riscv_bin[] __attribute__((aligned(4))) = {"
	od -An -v -tu1 "$T/rv.bin" | sed 's/  */,/g; s/^,//; s/$/,/'
	echo "};"
} > riscv_bin.h
cp "$T/rv.elf" "${KEEP_ELF:-/dev/null}"
