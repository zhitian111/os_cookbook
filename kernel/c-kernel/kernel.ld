/** @file
 * @brief 为固定课程 VM 分配内核、运行资源和启动页表的装载地址与虚拟地址。
 */
OUTPUT_ARCH(riscv)
/* 内核按高位 VMA 链接，而 OpenSBI 从 __kernel_entry_phys 的物理 LMA 进入。
 * VMA 是 CPU 启用分页后的运行地址，LMA 是固件实际装入 RAM 的地址。
 * AT(...) 只描述装载地址；真正的映射由构建器依据本 ELF 的 PT_LOAD 生成。 */
ENTRY(__kernel_entry_phys)

/* 高位映射恒定偏移：VMA = PA + DIRECT_MAP_OFFSET（以下地址/大小单位均为字节）。 */
/* 由镜像高位起点减去物理装载起点得到，可在两个别名间换算。 */
DIRECT_MAP_OFFSET = 0xffffffbf80000000;

/* 内核镜像固定包络；末尾另留 4 KiB 临时栈，代码/数据不能侵入它。 */
KERNEL_IMAGE_PHYS_START = 0x80200000;
KERNEL_IMAGE_PHYS_END = 0x82000000;
KERNEL_IMAGE_VMA_START = 0xffffffc000200000;
KERNEL_IMAGE_VMA_END = 0xffffffc002000000;
/* 物理入口使用镜像包络的最后一页，按 4 KiB 基本页保留。 */
BOOT_TEMP_STACK_BYTES = 0x00001000;
BOOT_TEMP_STACK_VMA = KERNEL_IMAGE_VMA_END - BOOT_TEMP_STACK_BYTES;
BOOT_TEMP_STACK_PHYS = BOOT_TEMP_STACK_VMA - DIRECT_MAP_OFFSET;
BOOT_ENTRY_VMA_TO_PHYS = DIRECT_MAP_OFFSET;

/* 正式栈固定 64 KiB，栈从 top 向低地址增长，使用自身独立映射。 */
/* 与前一包络末地址相隔 0x1000，留下一个未分配的页间隔。 */
KERNEL_STACK_PHYS_START = 0x82001000;
KERNEL_STACK_BYTES = 0x00010000;
KERNEL_STACK_VMA_START = 0xffffffc002001000;

/* 固定 16 MiB 内核堆，启动时初始化；不占用学生的动态物理页池。 */
/* 正式栈末尾再跳过一页，堆地址来自固定机器布局。 */
KERNEL_HEAP_PHYS_START = 0x82012000;
KERNEL_HEAP_BYTES = 0x01000000;
KERNEL_HEAP_VMA_START = 0xffffffc002012000;

/* 固定 64 KiB 启动页表区：启动汇编在此创建根、中间表及共享的镜像 L0 表。 */
BOOT_TABLES_PHYS_START = 0x83013000;
BOOT_TABLES_BYTES = 0x00010000;
BOOT_TABLES_VMA_START = 0xffffffc003013000;

/* 三个课程资源槽容量固定：ramdisk 36 MiB，测试 API 4 MiB，测试 ELF/目录 8 MiB。
 * 容量不是实际有效文件长度；有内容的范围由各槽 used_end/目录 end 标识。 */
RAMDISK_PHYS_START = 0x83023000;
RAMDISK_BYTES = 0x02400000;
RAMDISK_VMA_START = 0xffffffc003023000;
TESTCASE_API_PHYS_START = 0x85423000;
TESTCASE_API_BYTES = 0x00400000;
TESTCASE_API_VMA_START = 0xffffffc005423000;
TESTCASE_ELF_PHYS_START = 0x85823000;
TESTCASE_ELF_BYTES = 0x00800000;
TESTCASE_ELF_VMA_START = 0xffffffc005823000;

/* PT_LOAD 的 FLAGS：5=R|X，4=R，6=R|W；禁止用统一 RWX 映射代替段权限。
 * page_table.py 将这些真实段权限转换为启动 PTE，同时限定可映射的范围。 */
PHDRS
{
  kernel_text PT_LOAD FLAGS(5);
  boot_temp_stack PT_LOAD FLAGS(6);
  kernel_rodata PT_LOAD FLAGS(4);
  kernel_data PT_LOAD FLAGS(6);
  kernel_stack PT_LOAD FLAGS(6);
  kernel_heap PT_LOAD FLAGS(6);
  boot_page_tables PT_LOAD FLAGS(6);
  ramdisk PT_LOAD FLAGS(6);
  testcase_api PT_LOAD FLAGS(5);
  testcase_elf PT_LOAD FLAGS(4);
}

SECTIONS
{
  . = KERNEL_IMAGE_VMA_START;
  __kernel_image_start = KERNEL_IMAGE_VMA_START;
  __kernel_image_phys_start = KERNEL_IMAGE_PHYS_START;

  /* 入口必须在镜像首部；普通代码与启动代码进入 RX 段。
   * KEEP 保证即使启用垃圾回收，固件入口也不会因没有普通调用者而被删除。 */
  .text : AT(ADDR(.text) - DIRECT_MAP_OFFSET)
  {
    KEEP(*(.text.entry))
    *(.text .text.*)
  } :kernel_text

  . = ALIGN(0x1000);
  /* 页边界分开只读数据；BYTE(0) 使最小空工程也有真实只读 PT_LOAD。 */
  .rodata : AT(ADDR(.rodata) - DIRECT_MAP_OFFSET)
  {
    *(.rodata .rodata.*)
    BYTE(0)
  } :kernel_rodata

  . = ALIGN(0x1000);
  /* 普通可写状态；gp 放在小数据基准附近，供 psABI 的小数据寻址使用。 */
  .data : AT(ADDR(.data) - DIRECT_MAP_OFFSET)
  {
    *(.data .data.*)
    /* 加 0x800 把 gp 放在起点后 2048 字节，与有符号 12 位立即数的寻址窗口对应。 */
    __global_pointer$ = . + 0x800;
    *(.sdata .sdata.*)
  } :kernel_data

  . = ALIGN(0x1000);
  /* NOLOAD 表示占用运行内存而不存储初始文件字节；启动只清 [bss_start,bss_end)。
   * 不将堆、页表或资源槽包含进 BSS，避免清零它们的已有内容。 */
  .bss (NOLOAD) : AT(ADDR(.bss) - DIRECT_MAP_OFFSET)
  {
    __bss_start = .;
    *(.bss .bss.*)
    *(.sbss .sbss.*)
    *(COMMON)
    /* 即使普通 BSS 为空，也保留一个字节形成有效的运行时区间。 */
    . += 1;
    __bss_end = .;
  } :kernel_data
  /* used_end 是镜像实际段的末尾，image_end 则是整块预留包络的上界。 */
  __kernel_image_used_end = .;

  /* 临时栈在镜像包络尾部，用于物理入口阶段；切换高位后改用正式栈。
   * NOLOAD 栈无需在磁盘 ELF 中填入零字节。 */
  . = BOOT_TEMP_STACK_VMA;
  .boot_temp_stack (NOLOAD) : AT(BOOT_TEMP_STACK_PHYS)
  {
    __boot_temp_stack_start = .;
    . += BOOT_TEMP_STACK_BYTES;
    __boot_temp_stack_end = .;
    __boot_temp_stack_top = .;
  } :boot_temp_stack
  __boot_temp_stack_phys_start = BOOT_TEMP_STACK_PHYS;
  __boot_temp_stack_phys_end = BOOT_TEMP_STACK_PHYS + BOOT_TEMP_STACK_BYTES;
  __kernel_entry_phys = KERNEL_IMAGE_PHYS_START;
  /* 提供兼容的调试符号；真正汇编定义优先，物理别名供分页前断点使用。 */
  PROVIDE(__boot_entry_stack_ready = _start);
  __boot_entry_stack_ready_phys = __boot_entry_stack_ready - BOOT_ENTRY_VMA_TO_PHYS;
  ASSERT(__kernel_image_used_end <= __boot_temp_stack_start, "kernel image payload overlaps physical-entry temporary stack")
  ASSERT(__boot_temp_stack_end == KERNEL_IMAGE_VMA_END, "temporary stack must end at kernel image reservation boundary")

  __kernel_image_end = KERNEL_IMAGE_VMA_END;
  __kernel_image_phys_end = KERNEL_IMAGE_PHYS_END;

  /* 各预留区的 start/end 是半开区间边界；phys_* 供页表和内存管理定位物理范围。 */
  __kernel_stack_start = KERNEL_STACK_VMA_START;
  __kernel_stack_phys_start = KERNEL_STACK_PHYS_START;
  . = KERNEL_STACK_VMA_START;
  .kernel_stack (NOLOAD) : AT(KERNEL_STACK_PHYS_START)
  {
    . += KERNEL_STACK_BYTES;
  } :kernel_stack
  __kernel_stack_end = .;
  __kernel_stack_top = .;
  __kernel_stack_phys_end = KERNEL_STACK_PHYS_START + KERNEL_STACK_BYTES;

  __kernel_heap_start = KERNEL_HEAP_VMA_START;
  __kernel_heap_phys_start = KERNEL_HEAP_PHYS_START;
  . = KERNEL_HEAP_VMA_START;
  .kernel_heap (NOLOAD) : AT(KERNEL_HEAP_PHYS_START)
  {
    . += KERNEL_HEAP_BYTES;
  } :kernel_heap
  /* usable_end 约束分配器可交付的范围，reserved_end 则约束整个链接布局。 */
  __kernel_heap_usable_end = .;
  __kernel_heap_reserved_end = .;
  __kernel_heap_phys_reserved_end = KERNEL_HEAP_PHYS_START + KERNEL_HEAP_BYTES;

  __boot_page_tables_start = BOOT_TABLES_VMA_START;
  __boot_page_tables_phys_start = BOOT_TABLES_PHYS_START;
  . = BOOT_TABLES_VMA_START;
  .boot_page_tables : AT(BOOT_TABLES_PHYS_START)
  {
    KEEP(*(.boot_page_tables .boot_page_tables.*))
  } :boot_page_tables
  /* 汇编显式占用一页根表；end 仍覆盖完整 64 KiB，可供启动分配中间表。
   * 后面的 NOLOAD anchor 确保该区域拥有 PT_LOAD，不把整个保留区写入文件。 */
  __boot_page_tables_used_end = .;
  .boot_page_tables_anchor (NOLOAD) : AT(ADDR(.boot_page_tables_anchor) - DIRECT_MAP_OFFSET)
  {
    . += 1;
  } :boot_page_tables
  __boot_page_tables_end = BOOT_TABLES_VMA_START + BOOT_TABLES_BYTES;
  __boot_page_tables_phys_end = BOOT_TABLES_PHYS_START + BOOT_TABLES_BYTES;

  /* ramdisk 的 .incbin 字节进入 RW 段。读文件系统内容应使用真实有效范围，
   * end 是槽容量上界，不表示整个 36 MiB 都是有效镜像。 */
  __ramdisk_start = RAMDISK_VMA_START;
  __ramdisk_phys_start = RAMDISK_PHYS_START;
  . = RAMDISK_VMA_START;
  .ramdisk : AT(RAMDISK_PHYS_START)
  {
    KEEP(*(.ramdisk .ramdisk.*))
  } :ramdisk
  __ramdisk_used_end = .;
  .ramdisk_anchor (NOLOAD) : AT(ADDR(.ramdisk_anchor) - DIRECT_MAP_OFFSET)
  {
    . += 1;
  } :ramdisk
  __ramdisk_end = RAMDISK_VMA_START + RAMDISK_BYTES;
  __ramdisk_phys_end = RAMDISK_PHYS_START + RAMDISK_BYTES;
  ramdisk_start = __ramdisk_start;
  ramdisk_end = __ramdisk_end;

  /* 已编译的课程 API 固定进入 RX 槽；它们的可变状态仍在普通 data/bss。
   * start/used_end 标记实际 API 字节，end 仅限制此槽最大容量。 */
  __testcase_api_start = TESTCASE_API_VMA_START;
  __testcase_api_phys_start = TESTCASE_API_PHYS_START;
  . = TESTCASE_API_VMA_START;
  .testcase_api : AT(TESTCASE_API_PHYS_START)
  {
    KEEP(*(.testcase_api .testcase_api.*))
  } :testcase_api
  __testcase_api_used_end = .;
  .testcase_api_anchor (NOLOAD) : AT(ADDR(.testcase_api_anchor) - DIRECT_MAP_OFFSET)
  {
    . += 1;
  } :testcase_api
  __testcase_api_end = TESTCASE_API_VMA_START + TESTCASE_API_BYTES;
  __testcase_api_phys_end = TESTCASE_API_PHYS_START + TESTCASE_API_BYTES;
  testcase_api_start = __testcase_api_start;
  testcase_api_end = __testcase_api_end;

  /* 测试输入槽只保存不可变课程目录，直接调用函数按名称复制原始文件。
   * 宿主不再向此处注入ELF或选择请求；槽的固定位置与8MiB reservation不变。 */
  __testcase_elf_start = TESTCASE_ELF_VMA_START;
  __testcase_elf_phys_start = TESTCASE_ELF_PHYS_START;
  . = TESTCASE_ELF_VMA_START;
  .testcase_elf : AT(TESTCASE_ELF_PHYS_START)
  {
    __course_inputs_start = .;
    KEEP(*(.testcase_elf .testcase_elf.*))
    __course_inputs_end = .;
  } :testcase_elf
  __testcase_elf_used_end = .;
  .testcase_elf_anchor (NOLOAD) : AT(ADDR(.testcase_elf_anchor) - DIRECT_MAP_OFFSET)
  {
    . += 1;
  } :testcase_elf
  __testcase_elf_end = TESTCASE_ELF_VMA_START + TESTCASE_ELF_BYTES;
  __testcase_elf_phys_end = TESTCASE_ELF_PHYS_START + TESTCASE_ELF_BYTES;
  testcase_elf_start = __testcase_elf_start;
  testcase_elf_end = __testcase_elf_end;

  /* 链接时就拒绝越界：防止镜像覆盖固定区、保留容量漂移和资源溢出。
   * 构建器随后还会检查 probe/final 的真实映射一致性，不能绕过这些 ASSERT。 */
  ASSERT(__kernel_image_used_end <= KERNEL_IMAGE_VMA_END, "kernel image exceeds kernel reservation")
  ASSERT(SIZEOF(.kernel_stack) == KERNEL_STACK_BYTES, "kernel stack reservation size drift")
  ASSERT(SIZEOF(.kernel_heap) == KERNEL_HEAP_BYTES, "kernel heap reservation size drift")
  ASSERT(SIZEOF(.boot_page_tables) <= BOOT_TABLES_BYTES, "boot page tables exceed kernel reservation")
  ASSERT(SIZEOF(.ramdisk) <= RAMDISK_BYTES, "ramdisk exceeds reserved resource slot")
  ASSERT(SIZEOF(.testcase_api) <= TESTCASE_API_BYTES, "test API exceeds reserved resource slot")
  ASSERT(SIZEOF(.testcase_elf) <= TESTCASE_ELF_BYTES, "test ELF exceeds reserved resource slot")
}
