OUTPUT_ARCH(riscv)
ENTRY(_start)
SECTIONS {
  . = 0x10000;
  .payload : ALIGN(4) {
    KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*)
    *(.data .data.*) *(.sdata .sdata.*)
  }
  .bss (NOLOAD) : ALIGN(8) { *(.bss .bss.*) *(.sbss .sbss.*) }
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.eh_frame*) }
}
