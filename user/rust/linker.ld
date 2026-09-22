/* SPDX-License-Identifier: MIT */
/* argc/argv static RV64 user image: page-disjoint RX, R, and RW PT_LOADs. */
OUTPUT_ARCH(riscv)
ENTRY(_start)

PHDRS
{
  text PT_LOAD FLAGS(5);
  rodata PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}

SECTIONS
{
  . = 0x0000000000010000;
  .text : ALIGN(0x1000) {
    KEEP(*(.text._start))
    *(.text .text.*)
  } :text
  .rodata : ALIGN(0x1000) {
    *(.rodata .rodata.*)
    *(.srodata .srodata.*)
  } :rodata

  . = ALIGN(0x1000);
  .data : ALIGN(0x1000) {
    *(.data .data.*)
    *(.sdata .sdata.*)
  } :data
  .bss (NOLOAD) : ALIGN(0x1000) {
    *(.bss .bss.*)
    *(.sbss .sbss.*)
    *(COMMON)
  } :data

  /DISCARD/ : {
    *(.eh_frame .eh_frame.*)
    *(.comment .comment.*)
    *(.riscv.attributes)
  }
}
