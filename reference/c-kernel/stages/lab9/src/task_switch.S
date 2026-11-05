/** @file
 * @brief 按 RV64 调用约定切换任务内核栈和保存寄存器。
 */
/* U陷阱帧保留在原任务内核栈，只切换ABI要求的callee-saved寄存器。
 * KernelContext为ra、sp、s[12]；.irp在汇编期展开固定12条指令。
 */
    .section .text.oslab_task_switch,"ax",@progbits
    .option push
    .option norelax
    .option norvc
    .balign 4
    .globl oslab_task_switch
    .type oslab_task_switch,@function
oslab_task_switch:
    /* a0 指向旧现场；ra 与 sp 各八字节，随后十二个 s 寄存器按序排列。 */
    sd ra,   0(a0)
    sd sp,   8(a0)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
    sd s\n, ((\n + 2) * 8)(a0)
    .endr
    /* a1 指向新现场，恢复 ra 后的 ret 会转到目标任务的切换续点。 */
    ld ra,   0(a1)
    ld sp,   8(a1)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
    ld s\n, ((\n + 2) * 8)(a1)
    .endr
    ret
    .size oslab_task_switch, .-oslab_task_switch
    .option pop
    .section .note.GNU-stack,"",@progbits
/* 首次进入任务：内核栈留在sscratch，用户栈和参数遵循普通Arg ABI。 */
.section .text.oslab_task_enter,"ax",@progbits
.globl oslab_task_enter
oslab_task_enter:
    /* a2 是当前任务的 S 栈顶，下一次 U 陷阱将借此切回内核栈。 */
 csrw sscratch,a2
 csrw sepc,a0
    /* sstatus 位 8 为 SPP，清零使 sret 返回 U。 */
 li t0,0x100
 csrc sstatus,t0
    /* 位 5 为 SPIE，sret 将它复制到 SIE。 */
 li t0,0x20
 csrs sstatus,t0
 mv sp,a1
 mv a0,a3
    /* 栈首双字存放 argc，随后是 argv 指针表，所以 argv 等于 sp 加八。 */
 addi a1,sp,8
 li a2,0
 fence.i
 sret
