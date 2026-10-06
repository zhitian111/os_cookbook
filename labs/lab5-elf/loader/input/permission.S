/* U permission probes: a missing protection reaches exit 99, never PASS. */
.section .text.start,"ax",@progbits
.globl _start
_start:
#if ELF_PROBE_KIND == 1
    li t0,0x10000
    sb zero,0(t0)
#elif ELF_PROBE_KIND == 2
    li t0,0x11000
    sb zero,0(t0)
#elif ELF_PROBE_KIND == 3
    li t0,0x12000
    jalr t0
#elif ELF_PROBE_KIND == 4
    li t0,0x3ffffdf000
    lbu t1,0(t0)
#elif ELF_PROBE_KIND == 5
    mv t0,sp
    jalr t0
#else
#error unsupported permission probe
#endif
    li a0,99
    li a7,ELF_EXIT_CALL
    ecall
1: j 1b
.section .rodata,"a",@progbits
.quad 0x454c4650524f4245
.section .data,"aw",@progbits
.quad 0x1291291291291290
.section .bss,"aw",@nobits
.skip 4097
.section .note.GNU-stack,"",@progbits
