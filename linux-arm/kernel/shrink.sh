# SRAM 520 KB に収めるための、カーネルの変更。Linux 6.15 のフォルダーで実行する。何度流しても同じ結果になる
set -e
# 非常用に空けておく量。もとは最低 128 KB で、SRAM の 4 分の 1 を使う
sed -i 's/clamp(new_min_free_kbytes[^,]*, [0-9]*, 262144)/clamp(new_min_free_kbytes \/ 16, 4, 262144)/' mm/page_alloc.c
grep -q 'new_min_free_kbytes / 16, 4,' mm/page_alloc.c
# per-CPU の領域。もとは 1 コアでも 32 KB
sed -i -E 's/^(#define PCPU_MIN_UNIT_SIZE\s+)PFN_ALIGN\([0-9]+ << 10\)/\1PFN_ALIGN(8 << 10)/; s/^(#define PERCPU_DYNAMIC_(EARLY_SIZE|RESERVE)\s+)\([0-9]+ << /\1(8 << /' include/linux/percpu.h
[ "$(grep -cE '(PCPU_MIN_UNIT_SIZE|PERCPU_DYNAMIC_EARLY_SIZE|PERCPU_DYNAMIC_RESERVE)\s+(PFN_ALIGN)?\(8 << ' include/linux/percpu.h)" -ge 3 ]
# スレッドのスタック。もとは 8 KB。割り込みは別のスタックを使う
sed -i -E 's/^#define THREAD_SIZE_ORDER\s+1$/#define THREAD_SIZE_ORDER	0/' arch/arm/include/asm/thread_info.h
grep -qE '^#define THREAD_SIZE_ORDER\s+0$' arch/arm/include/asm/thread_info.h
# 数の決め打ちを小さくする: ファイル 名前 新しい値
num() { sed -i -E "s/^(#define $2\s+)\(?[0-9]+\)?/\1$3/" $1; grep -qE "^#define $2\s+$3\b" $1; }
num drivers/tty/n_tty.c N_TTY_BUF_SIZE 1024          # 端末の入力。もとは 4096 が 2 本で、16 KB 取られる
num mm/percpu.c PCPU_EMPTY_POP_PAGES_LOW 0           # per-CPU の予備を先に作らない (もとは 8 KB が 2 つ)
num mm/percpu.c PCPU_EMPTY_POP_PAGES_HIGH 0
num fs/dcache.c IN_LOOKUP_SHIFT 5                    # もとは 10 (4 KB)
num kernel/ucount.c UCOUNTS_HASHTABLE_BITS 4         # もとは 10 (4 KB)
num kernel/printk/printk.c PRB_AVGBITS 7             # 起動の記録の管理表を小さくする (もとは 11 KB)
# ワークキューの予備のスレッドを作らない。メモリーが足りないときに書き戻しを進めるための物で、1 本 7 KB ほど
sed -i 's/^\tif (!(wq->flags & WQ_MEM_RECLAIM))$/\tif (1)/' kernel/workqueue.c
grep -q '^	if (1)$' kernel/workqueue.c
num drivers/tty/serial/amba-pl011.c UART_NR 2        # もとは 14 個分
# kswapd を起こさない。空きを作る仕事は、メモリーが要るときにその場で行われる
sed -i '/^static int __init kswapd_init/,/^}/{/for_each_node_state/d;/kswapd_run(nid)/d;/^\tint nid;$/d}' mm/vmscan.c
! sed -n '/^static int __init kswapd_init/,/^}/p' mm/vmscan.c | grep -q kswapd_run
# プログラムのスタックを 4 KB にもできるようにする (もとは最低 8 KB)
sed -i 's/if (stack_size < PAGE_SIZE \* 2)/if (stack_size < PAGE_SIZE)/; s/^\t\tstack_size = PAGE_SIZE \* 2;/\t\tstack_size = PAGE_SIZE;/' fs/binfmt_elf_fdpic.c
grep -q 'if (stack_size < PAGE_SIZE)' fs/binfmt_elf_fdpic.c
num kernel/sched/wait_bit.c WAIT_TABLE_BITS 4        # もとは 8 (2 KB)
num kernel/printk/internal.h PRINTK_MESSAGE_MAX 512  # 画面に出す 1 行の作業場所。もとは 3 KB が 3 つ
num kernel/printk/internal.h PRINTKRB_RECORD_MAX 256
num mm/memblock.c INIT_MEMBLOCK_REGIONS 16           # もとは 128 (3 KB)
num arch/arm/include/asm/irq.h NR_IRQS_LEGACY 1      # 割り込みの管理。先に 16 個作らず、使う分だけ作る
# 読んだファイルの控え (ページキャッシュ) は、31 ページたまるまで「捨ててよい」名簿に載らない。この大きさの RAM では、
# その手前で尽きて、捨てられないまま残る。足りなくなったら、探す前に名簿へ載せる
grep -q '^	lru_add_drain();	/\* rp2350 \*/$' mm/vmscan.c || sed -i '/^static unsigned long do_try_to_free_pages/,/^retry:/s|^retry:|\tlru_add_drain();	/* rp2350 */\nretry:|' mm/vmscan.c
grep -q '^	lru_add_drain();	/\* rp2350 \*/$' mm/vmscan.c
