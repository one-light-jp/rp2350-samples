@ 最初に動く、いちばん小さなプログラム。シェルが入るまでの代わり
	.syntax unified
	.cpu cortex-m33
	.thumb
	.global _start
	.thumb_func
_start:
	movs r7, #4			@ write(1, msg, len)
	movs r0, #1
	adr r1, msg
	movs r2, #(end - msg)
	svc 0
	cmp r0, #(end - msg)		@ 全部書けたときだけ、次へ進む
	bne stop
1:	movw r7, #407			@ clock_nanosleep_time64(CLOCK_MONOTONIC, 0, &ts, 0) で 1 秒待つ
	movs r0, #1
	movs r1, #0
	adr r2, ts
	movs r3, #0
	svc 0
	cmp r0, #0
	bne stop
	movs r7, #4
	movs r0, #1
	adr r1, dot
	movs r2, #1
	svc 0
	b 1b
stop:	b .
	.balign 4
ts:	.word 1, 0, 0, 0		@ 秒、ナノ秒 (どちらも 64 ビット)
dot:	.ascii ".   "
msg:	.ascii "\nHello from user mode (Arm Cortex-M33)\n"
end:
