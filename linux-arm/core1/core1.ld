/* コア 1 のプログラムは、全部を SRAM の 0x20010000 から置く */
MEMORY { RAM (rwx) : ORIGIN = 0x20010000, LENGTH = 448K }
ENTRY(c1_entry)
SECTIONS {
  .all : {
    KEEP(*(.header))
    . = ALIGN(512); KEEP(*(.vectors))
    *(.text* .time_critical* .rodata* .srodata*)
    . = ALIGN(4); *(.after_data* .data* .scratch_x* .scratch_y* .mutex_array* .preinit_array* .init_array*)
    . = ALIGN(4);
  } > RAM
  .bss (NOLOAD) : { . = ALIGN(4); __bss_start__ = .; *(.bss* .uninitialized_data* COMMON) . = ALIGN(4); __bss_end__ = .; end = .; } > RAM
  __stack = ORIGIN(RAM) + LENGTH(RAM);
  __StackLimit = __stack - 4096; __HeapLimit = __StackLimit;
  ASSERT(__bss_end__ <= __StackLimit, "SRAM が足りません")
  /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .binary_info*) }
}
