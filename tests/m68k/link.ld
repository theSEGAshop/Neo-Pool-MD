ENTRY(_start)
SECTIONS {
  . = 0;
  .vectors : { KEEP(*(.vectors)) }
  . = 0x400;
  .text : { *(.text*) *(.rodata*) }
  .data : { *(.data*) }
  .bss : { __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; }
}
