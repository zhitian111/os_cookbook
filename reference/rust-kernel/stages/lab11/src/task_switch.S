/** @file
 * @brief 在两个内核栈之间切换，并为第一次运行的任务准备用户寄存器。
 */
    .section .text.oslab_task_switch,"ax",@progbits
    .option push
    .option norelax
    .option norvc
    .balign 4
    .globl oslab_task_switch
    .type oslab_task_switch,@function
oslab_task_switch:
    /* a0 指向当前任务的保存区。用户陷阱帧留在它自己的内核栈上。 */
    sd ra, 0(a0)
    sd sp, 8(a0)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
        sd s\n, ((\n + 2) * 8)(a0)
    .endr

    /* 从 a1 取回下一任务的现场。ret 用的是下一任务的 ra。 */
    ld ra, 0(a1)
    ld sp, 8(a1)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
        ld s\n, ((\n + 2) * 8)(a1)
    .endr
    ret
    .size oslab_task_switch, .-oslab_task_switch

    .section .text.oslab_task_enter,"ax",@progbits
    .balign 4
    .globl oslab_task_enter
    .type oslab_task_enter,@function
oslab_task_enter:
    /* a2 保存下次陷入要用的内核栈顶。a0 是第一条用户指令的地址。 */
    csrw sscratch, a2
    csrw sepc, a0
    li t0, 0x100
    csrc sstatus, t0
    li t0, 0x20
    csrs sstatus, t0

    /* 栈首是 argc，随后是 argv。只把 sp、a0 和 a1 传给新程序。 */
    mv sp, a1
    mv a0, a3
    addi a1, sp, 8
    .irp n,1,3,4,5,6,7,8,9,12,13,14,15
        mv x\n, zero
    .endr
    .irp n,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
        mv x\n, zero
    .endr
    fence.i
    sret
    .size oslab_task_enter, .-oslab_task_enter
    .option pop
    .section .note.GNU-stack,"",@progbits
