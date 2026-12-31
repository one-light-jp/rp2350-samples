# SRAM 520 KB に収めるための、カーネルの変更。Linux 6.15 のフォルダーで実行する。何度流しても同じ結果になる
set -e
# 非常用に空けておく量。もとは最低 128 KB で、SRAM の 4 分の 1 を使う
sed -i 's/clamp(new_min_free_kbytes, [0-9]*, 262144)/clamp(new_min_free_kbytes \/ 4, 16, 262144)/' mm/page_alloc.c
grep -q 'new_min_free_kbytes / 4, 16,' mm/page_alloc.c
# per-CPU の領域。もとは 1 コアでも 32 KB
sed -i -E 's/^(#define PCPU_MIN_UNIT_SIZE\s+)PFN_ALIGN\([0-9]+ << 10\)/\1PFN_ALIGN(8 << 10)/; s/^(#define PERCPU_DYNAMIC_(EARLY_SIZE|RESERVE)\s+)\([0-9]+ << /\1(8 << /' include/linux/percpu.h
[ "$(grep -cE '(PCPU_MIN_UNIT_SIZE|PERCPU_DYNAMIC_EARLY_SIZE|PERCPU_DYNAMIC_RESERVE)\s+(PFN_ALIGN)?\(8 << ' include/linux/percpu.h)" -ge 3 ]
# スレッドのスタック。もとは 8 KB。割り込みは別のスタックを使う
sed -i -E 's/^#define THREAD_SIZE_ORDER\s+1$/#define THREAD_SIZE_ORDER	0/' arch/arm/include/asm/thread_info.h
grep -qE '^#define THREAD_SIZE_ORDER\s+0$' arch/arm/include/asm/thread_info.h
