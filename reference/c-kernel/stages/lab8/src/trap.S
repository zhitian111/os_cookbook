/** @file
 * @brief 保存并恢复 RV64 陷阱现场，在 C 服务与 sret 之间转换。
 */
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
    /* 32 个通用寄存器加 5 个双字字段共 296 字节，栈按 16 字节对齐后是 304。 */
    .equ FRAME_SIZE, 304
oslab_trap_entry:
    /* sscratch is a kernel stack pointer in U, zero while in S. */
    csrrw sp, sscratch, sp
    /* 交换后读到零哨兵表示来自 S，须换回原 S 栈；来自 U 时此处已经是内核栈顶。 */
    beqz sp, .Lsupervisor_origin
    addi sp, sp, -FRAME_SIZE
    /* t0 为 x5，在其他代码借用 t0 前把原值存到 5×8 的槽。 */
    sd t0, 40(sp)
    csrr t0, sscratch
    sd t0, 16(sp)
    /* 处于 S 的整个处理期间使用零哨兵，嵌套 S 陷阱据此辨认栈来源。 */
    csrw sscratch, zero
    addi t0, sp, FRAME_SIZE
    sd t0, 288(sp)
    j .Lsave_common
.Lsupervisor_origin:
    csrrw sp, sscratch, sp
    addi sp, sp, -FRAME_SIZE
    /* t0 为 x5，在其他代码借用 t0 前把原值存到 5×8 的槽。 */
    sd t0, 40(sp)
    addi t0, sp, FRAME_SIZE
    sd t0, 16(sp)
    /* 字段位于 (32+4)×8，S 态返回保留零 sscratch。 */
    sd zero, 288(sp)
.Lsave_common:
    sd zero, 0(sp)
    .irp n,1,3,4,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    sd x\n, (\n * 8)(sp)
    .endr
    csrr t0, sstatus
    sd t0, 256(sp)
    csrr t0, sepc
    sd t0, 264(sp)
    csrr t0, scause
    sd t0, 272(sp)
    csrr t0, stval
    sd t0, 280(sp)
    mv a0, sp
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
    /* x2 是 sp（偏移 2×8），最后恢复它，避免提前丢失帧基址。 */
    ld sp, 16(sp)
    sret
    .size oslab_trap_entry, .-oslab_trap_entry
    .option pop
    .section .note.GNU-stack,"",@progbits
