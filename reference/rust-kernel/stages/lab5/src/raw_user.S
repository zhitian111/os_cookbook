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
 /* x0 至 x31 共占 256 字节，随后两槽（256、264）分别记录原 sstatus、satp。 */
 csrr t0,sstatus
 sd t0,256(a4)
 csrr t0,satp
 sd t0,264(a4)
 /* sstatus 第 1 位为 SIE，切换根和返回现场期间先屏蔽 S 态中断。 */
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
 /* a1 是用户入口虚址，sret 从 sepc 指定的位置开始取指。 */
 csrw sepc,a1
 /* a3 保存进入用户态后供下一次陷入使用的内核栈顶。 */
 csrw sscratch,a3
 /* 第 8 位 SPP 清零，使随后的 sret 选择 U 态。 */
 li t0,0x100
 csrc sstatus,t0
 /* 第 5 位 SPIE 置一，使 sret 按返回规则恢复中断状态。 */
 li t0,0x20
 csrs sstatus,t0
 /* 最后改用用户提供的栈；在 sret 之前不再依赖原 S 调用栈。 */
 mv sp,a2
 /* 根、入口与栈入参已使用完；首次无参U入口接收argc=0、argv=NULL。 */
 li a0,0
 li a1,0
 sret
.globl oslab_raw_user_resume
oslab_raw_user_resume:
 /* trap 已恢复调用者的 SP、callee-saved、S privilege 与返回 a0。 */
 ret
.size oslab_raw_user_run,.-oslab_raw_user_run
.option pop
.section .note.GNU-stack,"",@progbits
