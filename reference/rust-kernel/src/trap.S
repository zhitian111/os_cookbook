/* RV64陷阱帧依次为x[0..31]、sstatus、sepc、scause、stval、kernel_sp。
 * .irp是汇编期展开：xN始终存于N*8偏移，生成逐条sd/ld，没有运行期循环。
 * sp和临时使用的t0需单独保存，其他寄存器按统一布局展开，避免手工漏项。
 */
    .section .text.oslab_trap,"ax",@progbits
    .option push
    .option norelax
    .option norvc
    .balign 4
    .globl oslab_trap_entry
    .type oslab_trap_entry,@function
    /* 32 个通用寄存器加五个状态字共 296 字节，向上补齐到 16 字节得到 304。 */
    .equ FRAME_SIZE, 304
oslab_trap_entry:
    /* sscratch is a kernel stack pointer in U, zero while in S. */
    csrrw sp, sscratch, sp
    /* 交换后 sp 为零表示原本就在 S 态；非零值是 U 态陷入时预存的内核栈顶。 */
    beqz sp, .Lsupervisor_origin
    addi sp, sp, -FRAME_SIZE
    /* t0 即 x5，先保存于 5×8 的槽，后续才能用作搬运 CSR 的临时寄存器。 */
    sd t0, 40(sp)
    csrr t0, sscratch
    /* x2 对应原始 sp，以 2×8 为槽偏移；U 与 S 来源使用各自的被打断栈指针。 */
    sd t0, 16(sp)
    csrw sscratch, zero
    addi t0, sp, FRAME_SIZE
    /* 偏移 288 保存返回 U 前应写回 sscratch 的内核栈位置。 */
    sd t0, 288(sp)
    j .Lsave_common
.Lsupervisor_origin:
    csrrw sp, sscratch, sp
    addi sp, sp, -FRAME_SIZE
    /* t0 即 x5，先保存于 5×8 的槽，后续才能用作搬运 CSR 的临时寄存器。 */
    sd t0, 40(sp)
    addi t0, sp, FRAME_SIZE
    /* x2 对应原始 sp，以 2×8 为槽偏移；U 与 S 来源使用各自的被打断栈指针。 */
    sd t0, 16(sp)
    /* 返回 S 后 sscratch 继续以零表示已经在内核栈上。 */
    sd zero, 288(sp)
.Lsave_common:
    /* x0 恒零，帧仍为它保留第零槽，保证 xN 的偏移恒为 8N。 */
    sd zero, 0(sp)
    .irp n,1,3,4,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    sd x\n, (\n * 8)(sp)
    .endr
    /* 前 256 字节是 x0 至 x31；随后依次以 8 字节保存状态、PC、原因、故障地址。 */
    csrr t0, sstatus
    sd t0, 256(sp)
    csrr t0, sepc
    sd t0, 264(sp)
    csrr t0, scause
    sd t0, 272(sp)
    csrr t0, stval
    sd t0, 280(sp)
    mv a0, sp
    /* a0 指向可修改的 TrapFrame，分派可写回系统调用结果及恢复用的 sepc。 */
    call oslab_trap_dispatch
    /* S timer expiration is dispatched only at a safe U return boundary. */
    mv a0, sp
    call oslab_pre_user_return
    /* Synchronous handler may update the saved return CSR/register values. */
    ld t0, 256(sp)
    csrw sstatus, t0
    ld t0, 264(sp)
    csrw sepc, t0
    ld t0, 288(sp)
    csrw sscratch, t0
    .irp n,1,3,4,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    ld x\n, (\n * 8)(sp)
    .endr
    ld t0, 40(sp)
    /* 最后才恢复被打断的 sp，因为前面的所有 ld 都以当前陷阱帧为基址。 */
    ld sp, 16(sp)
    sret
    .size oslab_trap_entry, .-oslab_trap_entry
    .option pop
    .section .note.GNU-stack,"",@progbits
