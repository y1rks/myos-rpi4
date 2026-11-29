ENTRY(_start)
SECTIONS {
  . = 0x80000;
  .text : {
    KEEP(*(.text.boot))
    KEEP(*(.text.vectors))
    *(.text*)
  }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  .bss (NOLOAD) : {
    . = ALIGN(8);
    __bss_start = .;
    *(.bss*) *(COMMON)
    . = ALIGN(8);
    __bss_end = .;
    . = ALIGN(16);
    . += 0x4000;
    __stack_top = .;
  }
  /DISCARD/ : { *(.comment) *(.note*) }
}
