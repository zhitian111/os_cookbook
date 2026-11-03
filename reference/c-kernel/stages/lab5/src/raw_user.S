/** @file
 * @brief 在原始 S 调用现场与同步 U 执行之间往返。
 */
/* 正常同步 U 执行底座：保存调用者的 S 上下文，U exit/fault 后由真实
 * trap 处理恢复到本函数续点。这里不是测试 snapshot，也没有观察回调。
 * 布局是 user_entry::ReturnState；a4 指向调用者独占的静态保存区。
 */
.section .text.oslab_raw_user_run,"ax",@progbits
.option push
.option norvc
.option norelax
.balign 4
.globl oslab_raw_user_run
.type oslab_raw_user_run,@function
oslab_raw_user_run:
 /* xN保存到N*8偏移；汇编期展开不会改写基址a4或任何被保存寄存器。 */
 .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
 sd x\n, (\n * 8)(a4)
 .endr
 csrr t0,sstatus
    /* 32×8 后是 sstatus，下一双字偏移 264 保存 satp。 */
 sd t0,256(a4)
 csrr t0,satp
 sd t0,264(a4)
    /* 清除位 1（SIE）以避免在换栈与换根的中间状态处理 S 中断。 */
 csrci sstatus,2
 /* 同一个已激活根再次执行时，绝不写 satp 或 sfence.vma。
  * 真正换根才刷新；不能让这层执行支持替 unmap 修复遗留 TLB。
  */
 beq t0,a0,.Lsame_root
 csrw satp,a0
 sfence.vma
.Lsame_root:
 /* 新复制/改写的 U 代码必须同步取指；该义务不能由 sfence.vma 替代，
  * 也不允许借指令同步在同 root 强行清空数据翻译缓存。 */
 fence.i
 csrw sepc,a1
    /* a3 是同步执行器的 S 栈顶；用户 sp 保存在 a2。 */
 csrw sscratch,a3
    /* sstatus 位 8 为 SPP，清零使 sret 返回 U。 */
 li t0,0x100
 csrc sstatus,t0
    /* 位 5 为 SPIE，sret 将它复制到 SIE。 */
 li t0,0x20
 csrs sstatus,t0
 mv sp,a2
 /* 根、入口与栈入参已使用完；首次无参U入口接收argc=0、argv=NULL。 */
 li a0,0
    /* 这个阶段尚未交付 argv，参数寄存器初始化为零。 */
 li a1,0
 sret
.globl oslab_raw_user_resume
oslab_raw_user_resume:
 /* trap 已恢复调用者的 SP、callee-saved、S privilege 与返回 a0。 */
 ret
.size oslab_raw_user_run,.-oslab_raw_user_run
.option pop
.section .note.GNU-stack,"",@progbits
