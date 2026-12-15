/* link.ld - (gcc) the program at $4000; it must end below $020000 (gcc68k.sh checks) */
ENTRY(_start)
SECTIONS {
  . = 0x4000;
  .text : { *(.text.start) *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  . = ALIGN(4);
  __bss_start = .;
  .bss : { *(.bss*) *(COMMON) }
  . = ALIGN(4);
  _end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
