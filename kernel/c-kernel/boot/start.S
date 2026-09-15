/** @file
 * @brief 从 OpenSBI 交接处建立 Sv39、运行栈和固定内核堆。
 *
 * RV64 启动流程：本文件按 CPU 实际执行的顺序集中组织启动代码。
 *
 * OpenSBI → _start（物理入口、临时栈）
 *         → oslab_boot_after_entry（构造 Sv39 页表、写 satp、跳转高位）
 *         → oslab_boot_after_paging（正式栈、gp/tp、早期异常、BSS、堆）
 *         → oslab_main（C/Rust 内核入口，不返回）
 *
 * 内核链接在高位 VMA，OpenSBI 从其固定物理 LMA 进入；启用分页前只用
 * PC 相对地址访问本镜像。a0/a1 保持到运行时交接，a1 的固件 DTB 物理
 * 地址在初始化堆前保存，不在这里将它当作已映射的指针解引用。
 *
 * 下方同时保留启动页表存储与完整课程资源的链接段。映射描述符取自本次
 * 链接的真实 PT_LOAD，由 tools/page_table.py 生成到 BUILD_DIR/page_table_map.S。
 * 探测链接的等长占位描述符也由该工具生成到 BUILD_DIR，不是手写启动代码。
 */

/* 启动日志使用固定固件的DBCN Console Write Byte（EID 0x4442434e/FID 2）。
 * SBI保证除a0/a1外的寄存器不变，因此s10/s11保存固件交接参数，a2遍历UTF-8，
 * a3保存本段内部返回地址。启动自身只用s0..s9；本例不使用sp、gp、堆或BSS，
 * 可以在临时栈建立前打印。它只发出框架日志；学生UART接口仍由学生实现。
 * 规范：https://github.com/riscv-non-isa/riscv-sbi-doc/blob/master/src/ext-debug-console.adoc
 */
.macro OSLAB_BOOT_LOG message
    .option push
    .option norelax
    lla a2, \message
    lla a3, .Loslab_boot_puts
    jalr a3, 0(a3)
    .option pop
.endm

/* 阶段一：物理入口。建立 16 字节对齐的临时栈，再进入页表构造。 */
.section .text.entry,"ax",@progbits
.balign 4
.globl _start
.globl __kernel_entry
.type _start,@function
_start:
__kernel_entry:
  OSLAB_BOOT_LOG .Lboot_log_entry
  la sp, __boot_temp_stack_top
  andi sp, sp, -16
.globl __boot_entry_stack_ready
__boot_entry_stack_ready:
  OSLAB_BOOT_LOG .Lboot_log_stack
  /* 此时仍在物理地址运行；jal 是相对跳转，继续使用同一镜像的物理别名。 */
  jal zero, oslab_boot_after_entry
.size _start, .-_start

/* 阶段二：按实际映射描述符构造 Sv39 页表，启用分页并跳转高位。
 * 页表 reservation 保持 64 KiB；内核镜像、栈、堆、页表的高位/identity 别名共享一致的 L0，
 * L1 保持独立，避免给仅高位资源新增低地址别名。 */
    /* 基础页有 12 位页内偏移，因此一页为 2^12 字节。 */
.equ OSLAB_PAGE_SIZE,              4096
    /* PTE 位 0 表示有效，未置位时硬件不能沿此条目翻译。 */
    .equ OSLAB_PTE_V,                  0x001
    /* 位 1 允许读叶子映射。 */
    .equ OSLAB_PTE_R,                  0x002
    /* 位 2 允许写叶子，Sv39 要求可写页同时可读。 */
    .equ OSLAB_PTE_W,                  0x004
    /* 位 3 允许取指；中间表的 R、W、X 全清零。 */
    .equ OSLAB_PTE_X,                  0x008
    /* 位 6 是已访问标志。 */
    .equ OSLAB_PTE_A,                  0x040
    /* 位 7 是已写标志。 */
    .equ OSLAB_PTE_D,                  0x080
    /* 叶子权限含 V/A；可写页还含 D，启动期间不依赖缺页处理来补这些位。 */
    /* 0x43 合并有效位、读位和已访问位。 */
    .equ OSLAB_PTE_R_ONLY,             0x043
    /* 0x4b 在只读组合同样置执行位，供内核代码段使用。 */
    .equ OSLAB_PTE_RX,                 0x04b
    /* 0xc7 合并 V、R、W、A、D，供栈和可写数据使用。 */
    .equ OSLAB_PTE_RW,                 0x0c7
    /* RV64 的 satp.MODE 编码 8 选择三级 Sv39。 */
    .equ OSLAB_SATP_MODE_SV39,         8
    /* 描述符依次存放五个 64 位字段，共 5 × 8 字节。 */
    .equ OSLAB_DESCRIPTOR_BYTES,       40
    /* L0 叶子的低 12 位为页内偏移。 */
    .equ OSLAB_LEAF_SHIFT_4K,          12
    /* L1 叶子另含九位 VPN[0]，2^(12+9) 字节为 2 MiB。 */
    .equ OSLAB_LEAF_SHIFT_2M,          21
    /* 2^21 个字节，一个 L1 叶子可覆盖的连续物理区间。 */
    .equ OSLAB_LARGE_PAGE_SIZE,        0x00200000

    .section .text.physical_entry,"ax",@progbits
    .option push
    .option norelax
    .option norvc
    .balign 4
    .globl oslab_boot_after_entry
    .type oslab_boot_after_entry, @function
oslab_boot_after_entry:
    /* 先清零整个页表保留区，再从根表后的页开始分配中间表。
     * s0 保存根表物理地址，s1 是下一张空闲表，s2/s3 是描述符游标/末尾。
     * 这里的 lla 使用 PC 相对寻址：在物理别名处执行时，取到的也是物理地址，
     * 不能再减一次 DIRECT_MAP_OFFSET。只有下方 .quad 中显式保存的是高位目标。 */
    lla   s0, __boot_page_tables_start
    lla   t0, __boot_page_tables_end
    mv    t1, s0
.Lzero_tables:
    sd    zero, 0(t1)
    addi  t1, t1, 8
    /* t1 每次跨一个 RV64 双字，达到不含在区间内的 end 即结束。 */
    bltu  t1, t0, .Lzero_tables

    OSLAB_BOOT_LOG .Lboot_log_zero
    li    t0, OSLAB_PAGE_SIZE
    add   s1, s0, t0
    lla   s2, __oslab_boot_map_begin
    lla   s3, __oslab_boot_map_end

.Lnext_descriptor:
    /* 描述符区间为半开区间，只有全部消耗后才可以安装新根。 */
    bgeu  s2, s3, .Lactivate_sv39
    ld    s4, 0(s2)      /* 虚拟起址 */
    ld    s5, 8(s2)      /* 物理起址 */
    ld    s6, 16(s2)     /* 虚拟终址，不含此地址 */
    ld    s7, 24(s2)     /* 叶子 PTE 权限及 A/D 位 */
    ld    s8, 32(s2)     /* 允许的最大叶子页位移：12/21 */
    li    t0, OSLAB_LEAF_SHIFT_4K
    beq   s8, t0, .Lmax_leaf_shift_valid
    li    t0, OSLAB_LEAF_SHIFT_2M
    /* 生成器只支持 L0/L1 叶子；未知位移不能解释为硬件页大小。 */
    bne   s8, t0, .Lmapping_failure
.Lmax_leaf_shift_valid:

.Lmap_range:
    /* 默认使用 4 KiB；仅描述符允许、虚实地址均 2 MiB 对齐且剩余区间足够时，
     * 才在 L1 建立 2 MiB 叶子。边缘页仍使用 L0 的 4 KiB 叶子。 */
    bgeu  s4, s6, .Ldescriptor_done
    li    s9, OSLAB_PAGE_SIZE
    li    t5, OSLAB_LEAF_SHIFT_2M
    bne   s8, t5, .Lselect_leaf_done
    li    t5, OSLAB_LARGE_PAGE_SIZE
    or    t6, s4, s5
    srli  t6, t6, 12
    andi  t6, t6, 0x1ff
    /* 虚实地址的位 20..12 中任意一位非零，就只能在当前地址安装 4 KiB 叶子。 */
    bnez  t6, .Lselect_leaf_done
    sub   t6, s6, s4
    bltu  t6, t5, .Lselect_leaf_done
    mv    s9, t5
.Lselect_leaf_done:
    /* Sv39 根表为 L2：VA[38:30] 选择一个 8 字节 PTE。
     * 非叶 PTE 只置 V，指向 L1；物理页号按 (PA >> 12) << 10 编码。
     * 所有中间页表都取自固定保留区，s1 不得越过其 end。 */
    srli  t0, s4, 30
    andi  t0, t0, 511
    slli  t0, t0, 3
    add   t0, s0, t0
    ld    t1, 0(t0)
    bnez  t1, .Lroot_present
    lla   t3, __boot_page_tables_end
    /* s1 是待分配表页的起址，等于保留区末地址已经没有整页可用。 */
    bgeu  s1, t3, .Lmapping_failure
    mv    t2, s1
    li    t3, OSLAB_PAGE_SIZE
    add   s1, s1, t3
    srli  t1, t2, 12
    slli  t1, t1, 10
    ori   t1, t1, OSLAB_PTE_V
    sd    t1, 0(t0)
.Lroot_present:
    andi  t2, t1, OSLAB_PTE_R | OSLAB_PTE_W | OSLAB_PTE_X
    /* 上级 PTE 带 R/W/X 已是叶子，不能把其页号解引用成表。 */
    bnez  t2, .Lmapping_failure
    srli  t2, t1, 10
    slli  t2, t2, 12     /* t2 = L1 表的物理地址 */
    srli  t0, s4, 21
    andi  t0, t0, 511
    slli  t0, t0, 3
    add   t0, t2, t0     /* t0 = 由 VA[29:21] 选出的 L1 PTE 地址 */

    /* L1 大页叶子：不能覆盖已有条目，权限来自真实段而不是统一 RWX。 */
    li    t5, OSLAB_LARGE_PAGE_SIZE
    bne   s9, t5, .Lsmall_leaf
    ld    t1, 0(t0)
    bnez  t1, .Lmapping_failure
    srli  t1, s5, 12
    slli  t1, t1, 10
    or    t1, t1, s7
    sd    t1, 0(t0)
    j     .Ladvance_mapping

.Lsmall_leaf:

    ld    t1, 0(t0)
    bnez  t1, .Llevel_zero_present
    /* 4 KiB 页需由 L1 继续指向 L0，再用 VA[20:12] 选择叶子。
     * 内核镜像、栈、堆和启动页表的高位/identity 别名物理页、权限和空洞相同，
     * 因此共享它们的 L0 表；各自的 L1 独立，避免仅高位的课程资源
     * 意外获得低地址别名。生成器保证高位描述符在对应 identity 描述符之前。
     * 这也避免重复镜像 L0 页耗尽固定 64 KiB 页表空间。 */
    /* 只有恒等别名才能反查对应高位表；高位映射自己分配子表。 */
    bne   s4, s5, .Lallocate_level_zero
    lla   t3, __kernel_image_start
    bltu  s4, t3, .Lallocate_level_zero
    lla   t4, __boot_page_tables_end
    bgeu  s4, t4, .Lallocate_level_zero
    lla   t3, .Ldirect_offset
    ld    t3, 0(t3)
    add   t4, s4, t3
    srli  t3, t4, 30
    andi  t3, t3, 511
    slli  t3, t3, 3
    add   t3, s0, t3
    ld    t3, 0(t3)
    /* 高位别名应已建立；找不到高位根项意味着描述符顺序或范围有误。 */
    beqz  t3, .Lmapping_failure
    andi  t1, t3, OSLAB_PTE_R | OSLAB_PTE_W | OSLAB_PTE_X
    bnez  t1, .Lmapping_failure
    srli  t3, t3, 10
    slli  t3, t3, 12
    srli  t4, t4, 21
    andi  t4, t4, 511
    slli  t4, t4, 3
    add   t3, t3, t4
    ld    t1, 0(t3)
    beqz  t1, .Lmapping_failure
    sd    t1, 0(t0)
    j     .Llevel_zero_present
.Lallocate_level_zero:
    lla   t4, __boot_page_tables_end
    bgeu  s1, t4, .Lmapping_failure
    mv    t3, s1
    li    t4, OSLAB_PAGE_SIZE
    add   s1, s1, t4
    srli  t1, t3, 12
    slli  t1, t1, 10
    ori   t1, t1, OSLAB_PTE_V
    sd    t1, 0(t0)
.Llevel_zero_present:
    andi  t3, t1, OSLAB_PTE_R | OSLAB_PTE_W | OSLAB_PTE_X
    bnez  t3, .Lmapping_failure
    srli  t3, t1, 10
    slli  t3, t3, 12
    srli  t0, s4, 12
    andi  t0, t0, 511
    slli  t0, t0, 3
    add   t0, t3, t0
    ld    t1, 0(t0)
    srli  t4, s5, 12
    slli  t4, t4, 10
    or    t4, t4, s7
    /* 共享的叶子必须与高位别名已经写入的 PTE 完全一致。
     * 即使指向同一物理页，权限不同也视为错误，不能静默覆盖。 */
    beq   t1, t4, .Ladvance_mapping
    bnez  t1, .Lmapping_failure
    sd    t4, 0(t0)

.Ladvance_mapping:
    add   s4, s4, s9
    add   s5, s5, s9
    j     .Lmap_range

.Ldescriptor_done:
    addi  s2, s2, OSLAB_DESCRIPTOR_BYTES
    j     .Lnext_descriptor

.Lactivate_sv39:
    OSLAB_BOOT_LOG .Lboot_log_maps
    /* 页表已完整：satp[63:60] 选 Sv39，低位为根表物理页号。
     * 前后 sfence.vma 同步地址转换。写 satp 后暂时仍从 identity 别名运行，
     * lla 取到 .Lhigh_target 的当前位置；从其中加载绝对高位 VMA 再 jalr，
     * 这样下一阶段才真正切换到高位 PC，而不是只设置 satp 就假定已在高位。 */
    lla   t0, __boot_page_tables_end
    bgtu  s1, t0, .Lmapping_failure
    srli  t0, s0, 12
    li    t1, OSLAB_SATP_MODE_SV39
    slli  t1, t1, 60
    or    t0, t0, t1
    sfence.vma zero, zero
    csrw  satp, t0
    sfence.vma zero, zero
    OSLAB_BOOT_LOG .Lboot_log_satp
    lla   t0, .Lhigh_target
    ld    t0, 0(t0)
    jalr  zero, 0(t0)

.Lmapping_failure:
    OSLAB_BOOT_LOG .Lboot_log_map_failed
    /* 描述符、重叠权限或页表容量错误：打印阶段并停驻，不启用半张页表。 */
.Lmapping_park:
    wfi
    jal   zero, .Lmapping_park

.Loslab_boot_puts:
    mv s10, a0
    mv s11, a1
    li a6, 2
    li a7, 0x4442434e
.Loslab_boot_next_byte:
    lbu a0, 0(a2)
    /* a2 遍历 NUL 结尾日志字节。读到零时恢复固件交接参数并返回。 */
    beqz a0, .Loslab_boot_log_done
    ecall
    addi a2, a2, 1
    j .Loslab_boot_next_byte
.Loslab_boot_log_done:
    mv a0, s10
    mv a1, s11
    jalr zero, 0(a3)

    .balign 8
.Lhigh_target:
    .quad oslab_boot_after_paging
.Ldirect_offset:
    .quad DIRECT_MAP_OFFSET

    /* 真正的描述符在本次 BUILD_DIR/page_table_map.S 中，由实际 PT_LOAD 生成。 */
    .option pop
    .size oslab_boot_after_entry, . - oslab_boot_after_entry

/* 阶段三：高位运行时。先换正式栈，再建立 ABI 状态、清 BSS、初始化堆。 */
.section .text.oslab_runtime,"ax",@progbits
    .option push
    .option norelax
    .option norvc
    .balign 4
    .globl oslab_boot_after_paging
    .type oslab_boot_after_paging, @function
oslab_boot_after_paging:
    OSLAB_BOOT_LOG .Lboot_log_high
    /* 3.1 正式内核栈：高位 PC 下的 lla 取到高位栈顶。
     * 安装它之前不能使用旧sp访问栈；无栈SBI日志只读取已映射常量。 */
    lla   sp, __kernel_stack_top

    /* 3.2 psABI 的 gp/tp 状态：gp 指向链接器安排的小数据基准，tp 暂置零。
     * norelax 防止 gp 初始化被改写为依赖尚未初始化 gp 的指令。 */
    lla   gp, __global_pointer$
    addi  tp, zero, 0
    OSLAB_BOOT_LOG .Lboot_log_abi

    /* 3.3 stvec 先指向早期异常入口；sie 清零禁用各 S 态中断源，
     * sstatus.SIE 清零禁用全局 S 态中断。学生内核准备好自己的异常处理后再接管。 */
    lla   t0, oslab_early_trap
    csrw  stvec, t0
    csrw  sie, zero
    csrci sstatus, 2
    OSLAB_BOOT_LOG .Lboot_log_bss

    /* 3.4 只清零链接脚本规定的普通 BSS，不清固定资源或其他 reservation。 */
    lla   t0, __bss_start
    lla   t1, __bss_end
.Lclear_bss:
    /* t0 指向下一待清字节，等于末地址时必须停止写入。 */
    bgeu  t0, t1, .Lbss_ready
    sb    zero, 0(t0)
    addi  t0, t0, 1
    j     .Lclear_bss

.Lbss_ready:
    /* 堆调用可覆盖调用者保存的 a1，所以先保存 OpenSBI 的 DTB 物理地址。
     * 该值只是固件交接信息；当前页表不保证 DTB 已映射，不在这里解引用它。 */
    lla   t0, oslab_firmware_dtb_phys
    sd    a1, 0(t0)
    OSLAB_BOOT_LOG .Lboot_log_heap

    /* 3.5 固定内核堆初始化成功后，才允许进入 oslab_main。 */
    call  oslab_heap_initialize
    /* 堆初始化按布尔值返回，失败时 oslab_main 无法安全申请对象。 */
    beqz  a0, oslab_heap_init_failed
    OSLAB_BOOT_LOG .Lboot_log_main
    call  oslab_main

    /* oslab_main 按 ABI 不返回；意外返回时打印失败阶段并停驻。 */
    .globl oslab_kernel_returned
oslab_kernel_returned:
    OSLAB_BOOT_LOG .Lboot_log_returned
.Lreturned_park:
    wfi
    j     .Lreturned_park

    /* 堆初始化失败时打印阶段并停驻，不以不可用的堆继续进入内核。 */
    .globl oslab_heap_init_failed
oslab_heap_init_failed:
    OSLAB_BOOT_LOG .Lboot_log_heap_failed
.Lheap_failed_park:
    wfi
    j     .Lheap_failed_park
    .size oslab_boot_after_paging, . - oslab_boot_after_paging

    .section .data.oslab_boot,"aw",@progbits
    .balign 8
    .globl oslab_firmware_dtb_phys
    .type oslab_firmware_dtb_phys, @object
oslab_firmware_dtb_phys:
    .quad 0
    .size oslab_firmware_dtb_phys, 8

    .section .text.oslab_runtime,"ax",@progbits
    .balign 4
    .globl oslab_early_trap
    .type oslab_early_trap, @function
oslab_early_trap:
    OSLAB_BOOT_LOG .Lboot_log_early_trap
    /* 正式trap尚未安装时，保留sepc/scause/stval并停驻。
     * 不能再执行ebreak：它会覆盖原始异常现场并递归进入本入口。 */
.Learly_trap_park:
    wfi
    j     .Learly_trap_park
    .size oslab_early_trap, . - oslab_early_trap
    .option pop

/* 链接存储：页表 reservation 的第一 4 KiB 是 Sv39 根；其余空间由链接脚本保留。 */
.section .boot_page_tables,"aw",@nobits
    .balign 4096
    .space 4096

/* 固定课程资源：ramdisk 可写，测试 API 可执行，输入目录只读。
 * API 的原生对象另由构建器直接链接；输入槽只保存不可变目录，不接收宿主注入。
 * .incbin 将生产好的文件字节原样嵌入，不在启动时再从主机读文件；各段 VMA/LMA
 * 和最大容量由 kernel.ld 决定。完整资源固定链接，评判菜单只筛选宿主结果。
 * API 中的可变状态仍在普通 .data/.bss，不能写入这里的可执行/只读段。 */
#ifdef OSLAB_RAMDISK_PATH
    .section .ramdisk,"aw",@progbits
    .incbin OSLAB_RAMDISK_PATH
#endif
#ifdef OSLAB_TESTCASE_ELF_PATH
    .section .testcase_elf,"a",@progbits
    .incbin OSLAB_TESTCASE_ELF_PATH
#endif


    .section .rodata.oslab_boot_log,"a",@progbits
.Lboot_log_entry:
    .asciz "[框架启动 01] 已到达物理入口，开始建立临时栈。\n"
.Lboot_log_stack:
    .asciz "[框架启动 02] 临时栈已16字节对齐，开始清启动页表。\n"
.Lboot_log_zero:
    .asciz "[框架启动 03] 页表保留区已清零，开始映射实际装载段。\n"
.Lboot_log_maps:
    .asciz "[框架启动 04] 启动映射已完成，准备启用Sv39。\n"
.Lboot_log_satp:
    .asciz "[框架启动 05] Sv39已启用，当前仍在低位别名，准备跳高位。\n"
.Lboot_log_high:
    .asciz "[框架启动 06] 已进入高位PC，准备切换正式内核栈。\n"
.Lboot_log_abi:
    .asciz "[框架启动 07] 正式栈与gp/tp已就绪，开始安装早期异常入口。\n"
.Lboot_log_bss:
    .asciz "[框架启动 08] 早期异常入口已安装，S中断关闭，开始清普通BSS。\n"
.Lboot_log_heap:
    .asciz "[框架启动 09] BSS已清零，固件信息已保存，开始初始化内核堆。\n"
.Lboot_log_main:
    .asciz "[框架启动 10] 内核堆已就绪，交给自己的oslab_main。\n"
.Lboot_log_map_failed:
    .asciz "[框架启动失败] 页表描述符、权限重叠或页表容量错误。\n"
.Lboot_log_heap_failed:
    .asciz "[框架启动失败] 内核堆初始化失败。\n"
.Lboot_log_returned:
    .asciz "[框架启动失败] oslab_main意外返回，入口应持续运行。\n"
.Lboot_log_early_trap:
    .asciz "[框架启动失败] 正式陷阱入口接管前发生异常，已保留现场。\n"

    .section .note.GNU-stack,"",@progbits
