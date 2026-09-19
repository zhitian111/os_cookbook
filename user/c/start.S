/* SPDX-License-Identifier: MIT */
/* the user startup ABI: entry a0=argc, a1=argv. This object is opt-in for C applications;
 * it does not replace kernel startup. */
    .section .text.start,"ax",@progbits
    .globl _start
    .type _start,@function
_start:
    call main
    tail oslab_sys_exit
    .size _start, .-_start
    .section .note.GNU-stack,"",@progbits
