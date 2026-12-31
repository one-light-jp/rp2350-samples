OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x20080000, LENGTH = 4K - 512 }   /* 終わりの 512 バイトは、スタック */
SECTIONS {
	.text : { KEEP(*(.start)) *(.text*) *(.rodata* .srodata*) *(.data* .sdata* .bss* .sbss* COMMON) } > RAM
	__global_pointer$ = 0x20080800;
	/DISCARD/ : { *(.comment) *(.riscv.attributes) *(.eh_frame*) *(.note*) }
}
