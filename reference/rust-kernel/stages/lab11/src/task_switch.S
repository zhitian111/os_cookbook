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
    /* a0 指向 old；保存 ra 作为恢复时 ret 的目标，第 0 槽即返回地址。 */
    sd ra,   0(a0)
    /* 第 1 槽记录旧内核栈；用户寄存器的陷阱帧仍留在这张栈上。 */
    sd sp,   8(a0)
    /* s0 至 s11 从第 2 槽开始，偏移为 (寄存器序号+2)×8。 */
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
    sd s\n, ((\n + 2) * 8)(a0)
    .endr
    /* a1 指向 next；恢复 ra 和 sp 后将沿下一任务的原调用链继续。 */
    ld ra,   0(a1)
    ld sp,   8(a1)
    /* s0 至 s11 从第 2 槽开始，偏移为 (寄存器序号+2)×8。 */
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11
    ld s\n, ((\n + 2) * 8)(a1)
    .endr
    /* 以新 ra 恢复旧调用点，首次运行的新任务则从预设入口开始。 */
    ret
    .size oslab_task_switch, .-oslab_task_switch
    .option pop
    .section .note.GNU-stack,"",@progbits
