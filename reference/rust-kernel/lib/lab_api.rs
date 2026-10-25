//! 课程检测入口与正常功能的C ABI声明，不含学生内核实现。
//! 我们在src实现正常语义API，完成初始化后调用已提供的课程入口。
//! 用户测例仍由学生的ELF装载、系统调用、调度等正常路径执行。

/// 正常同步U执行终态：reason=1为合法exit，reason=2为负errno同步错误。
/// 这是16字节功能结果，不含CPU寄存器、私有帧或评分观察字段。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabUserResult {
    /// 正常为退出状态，异常为负 errno。
    pub status: i64,
    /// 结束原因的 ABI 标签，1 为 exit，2 为同步异常。
    pub reason: u64,
}

// 实验入口由课程对象完整提供；先完成相应实验初始化，再调用一次。
// 所有公开测试入口均返回原内核流程，测试结束后可以继续正常运行。
unsafe extern "C" {
    /// 实验一：被测 UART 的 put、try_get、flush 已实现并可用。
    pub fn oslab_judge_lab_1_testcase();
    // 完整组依次执行三个TX测试用例和三个RX测试用例，全部返回。
    /// 运行本组的 6 个公开用例，包括“单字节准确发送”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_1_group_uart_testcase();
    /// UART-01 单字节准确发送。验证单字节发送不丢失也不改变值。
    pub fn oslab_judge_lab_1_case_uart_tx_single_testcase();
    /// UART-02 文本发送值与顺序。验证文本发送保留字符值与顺序。
    pub fn oslab_judge_lab_1_case_uart_tx_ordered_testcase();
    /// UART-03 长文本完整发送与排空。验证较长日志完整到达且 `flush` 完成待发送字节。
    pub fn oslab_judge_lab_1_case_uart_tx_long_testcase();
    /// UART-04 空轮询立即无输入。验证空接收轮询不会阻塞或返回旧字节。
    pub fn oslab_judge_lab_1_case_uart_rx_empty_testcase();
    /// UART-05 注入字符消费一次。验证普通输入字符只被消费一次。
    pub fn oslab_judge_lab_1_case_uart_rx_once_testcase();
    /// UART-06 顺序注入与一次消费。验证命令字符按顺序且仅消费一次。
    pub fn oslab_judge_lab_1_case_uart_rx_ordered_testcase();
    /// 实验二：已提供接口、内核堆和平台边界的十一项可返回练习。
    pub fn oslab_judge_lab_2_testcase();
    // 完成接口与内核堆练习后返回，不改变内核后续运行。
    /// 运行本组的 8 个公开用例，包括“独立外部对象直接调用”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_2_group_practice_testcase();
    /// interfaces.direct 独立外部对象直接调用。观察跨独立对象的参数和返回值。
    pub fn oslab_judge_lab_2_case_interfaces_direct_testcase();
    /// interfaces.callback 外部对象同步回调一次。观察同步回调的方向与调用次数。
    pub fn oslab_judge_lab_2_case_interfaces_callback_testcase();
    /// interfaces.resource-boundaries 链接资源半开边界。理解资源槽容量、已用长度和可读取字节。
    pub fn oslab_judge_lab_2_case_interfaces_resource_boundaries_testcase();
    /// heap.allocate-read 提供堆的合法分配与读回。使用已提供堆，检查对象范围、对齐和真实RAM读写。
    pub fn oslab_judge_lab_2_case_heap_allocate_read_testcase();
    /// heap.invalid-preserve 非法堆请求保留存活对象。检查非法堆请求不损坏既存对象。
    pub fn oslab_judge_lab_2_case_heap_invalid_preserve_testcase();
    /// heap.exhaust-preserve 堆耗尽保留存活对象。检查真实堆耗尽仍保留存活数据。
    pub fn oslab_judge_lab_2_case_heap_exhaust_preserve_testcase();
    /// heap.release-reuse 释放后堆容量可再用。检查释放后的实际容量可再次使用。
    pub fn oslab_judge_lab_2_case_heap_release_reuse_testcase();
    /// heap.restore-sie 堆调用保持SIE状态。检查堆调用保留调用前中断开关。
    pub fn oslab_judge_lab_2_case_heap_restore_sie_testcase();
    /// 实验二：给定平台常量和链接边界练习，无页分配器前置。
    pub fn oslab_judge_lab_2_group_platform_testcase();
    /// platform.constants 给定平台十三字段。读取两套框架的十三个给定平台字段。
    pub fn oslab_judge_lab_2_case_platform_constants_testcase();
    /// platform.boundaries 七个完整页面边界分类。按完整4KiB页面而非只看起点分类。
    pub fn oslab_judge_lab_2_case_platform_boundaries_testcase();
    /// platform.reservations 完整保留区与可用页数。核对保留区集合与可用页数量。
    pub fn oslab_judge_lab_2_case_platform_reservations_testcase();
    /// 实验三：已完成陷阱和受控用户进入的正常初始化。
    pub fn oslab_judge_lab_3_testcase();
    /// 运行本组的 6 个公开用例，包括“U陷阱前后寄存器保持”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_3_group_trap_testcase();
    /// TRAP-01 U陷阱前后寄存器保持。检查未知ecall前后全部通用寄存器保持。
    pub fn oslab_judge_lab_3_case_trap_registers_testcase();
    /// TRAP-02 ecall精确前进四字节。检查32位ecall后第一条指令真正执行。
    pub fn oslab_judge_lab_3_case_trap_sepc_testcase();
    /// TRAP-03 U ecall分派与正常退出。检查U ecall通过正常分派而非被当成不支持异常。
    pub fn oslab_judge_lab_3_case_trap_scause_testcase();
    /// TRAP-04 未知调用返回ENOSYS。未知调用可返回ENOSYS而继续用户执行，并保留同步执行的完整退出状态。
    pub fn oslab_judge_lab_3_case_trap_bad_syscall_testcase();
    /// TRAP-05 连续三次调用逐次推进。连续三次陷入均向前执行，并保留同步执行的完整退出状态。
    pub fn oslab_judge_lab_3_case_trap_continuous_testcase();
    /// TRAP-06 真实S计时器中断并恢复。检查真实timer事件处理后U计算仍正确完成。
    pub fn oslab_judge_lab_3_case_trap_s_timer_testcase();
    /// 当前没有U程序执行时增加借用映射；run返回不撤销映射，也不转移物理页所有权。
    /// 失败保持原映射，不留下本次新增映射或消耗页表资源。
    ///
    /// - `va`：请求位置的用户虚拟地址，映射与撤销时须页对齐。
    /// - `pa`：基础页的物理首地址，按页对齐。
    /// - `bytes`：此次操作的字节数。
    /// - `permissions`：课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
    pub fn oslab_user_map(va: u64, pa: u64, bytes: u64, permissions: u64) -> i32;
    /// 进入已准备的受控U空间；不依赖ELF、调度器或测试hook。
    ///
    /// - `entry`：用户入口的虚拟字节地址，须满足指令对齐。
    /// - `sp`：用户初始栈顶虚拟地址，按 16 字节对齐。
    pub fn oslab_user_enter(entry: u64, sp: u64) -> !;
    /// 同步进入早期借用空间；rc<0尚未执行且out不变，rc0恢复S上下文。
    ///
    /// - `entry`：用户入口的虚拟字节地址，须满足指令对齐。
    /// - `sp`：用户初始栈顶虚拟地址，按 16 字节对齐。
    /// - `out`：接收实际 U 态终止状态和原因的 S 态可写对象。
    pub fn oslab_user_run(entry: u64, sp: u64, out: *mut OslabUserResult) -> i32;
}

/// 地址查询返回的正常映射信息，不暴露私有PTE或监控字段。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabMapping {
    /// 真实物理地址，含查询虚拟地址的页内偏移。
    pub physical: u64,
    /// R=1、W=2、X=4、U=8，使用课程语义位。
    pub permissions: u64,
    /// 运行期用户叶固定为4096字节。
    pub page_bytes: u64,
}
/// 课程权限字的第 0 位表示读。将 1 左移 0 位得到此掩码，内核再换成硬件 PTE 位。
pub const OSLAB_MEM_READ: u64 = 1;
/// 课程权限字的第 1 位表示写。将 1 左移 1 位得到此掩码，内核再换成硬件 PTE 位。
pub const OSLAB_MEM_WRITE: u64 = 2;
/// 课程权限字的第 2 位表示执行。将 1 左移 2 位得到此掩码，内核再换成硬件 PTE 位。
pub const OSLAB_MEM_EXEC: u64 = 4;
/// 课程权限字的第 3 位表示用户态访问。将 1 左移 3 位得到此掩码，内核再换成硬件 PTE 位。
pub const OSLAB_MEM_USER: u64 = 8;

// 以下是我们实现的正常功能API，课程driver直接调用。句柄只由内核解释。
// 裸指针是有效的S态借用，不能把未经验证的U指针直接交给这些入口。
unsafe extern "C" {
    /// alloc成功转交页；失败不改写输出。free只归还仍由调用者持有的页。
    ///
    /// - `physical`：成功时接收物理页首地址的可写位置。
    pub fn oslab_page_alloc(physical: *mut u64) -> i32;
    /// 归还当前由调用者持有的一整页。 成功返回 0，错误返回负 errno。
    ///
    /// - `physical`：普通物理页的页首地址，单位为字节。
    pub fn oslab_page_free(physical: u64) -> i32;
    /// 创建成功写句柄，失败保持输出；销毁前须切离其页表和栈。
    ///
    /// - `space`：成功时接收新地址空间句柄的可写位置。
    pub fn oslab_space_create(space: *mut *mut core::ffi::c_void) -> i32;
    /// 销毁已切离的地址空间，回收私有页表及仍归该空间的页。 成功为 0，失败返回负 errno。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    pub fn oslab_space_destroy(space: *mut core::ffi::c_void) -> i32;
    /// map成功后空间拥有backing；unmap成功交还调用者并完成TLB失效。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `va`：请求位置的用户虚拟地址，映射与撤销时须页对齐。
    /// - `pa`：基础页的物理首地址，按页对齐。
    /// - `permissions`：课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
    pub fn oslab_space_map(space: *mut core::ffi::c_void, va: u64, pa: u64, permissions: u64) -> i32;
    /// 撤销一页映射并把物理页交还给调用者。 成功为 0，失败为负 errno 且保留原输出。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `va`：请求位置的用户虚拟地址，映射与撤销时须页对齐。
    /// - `physical`：成功时接收物理页首地址的可写位置。
    pub fn oslab_space_unmap(space: *mut core::ffi::c_void, va: u64, physical: *mut u64) -> i32;
    /// 在指定空间中查询含页内偏移的地址翻译与访问权限。 成功为 0，无映射为 -ENOENT，其他错误返回相应负 errno。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `va`：请求位置的用户虚拟地址，映射与撤销时须页对齐。
    /// - `mapping`：接收含页内偏移的物理地址、语义权限和页长的输出对象。
    pub fn oslab_space_lookup(space: *mut core::ffi::c_void, va: u64, mapping: *mut OslabMapping) -> i32;
    /// 零页范围整体提交；失败撤销本次分配，保留原映射与内容。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `va`：请求位置的用户虚拟地址，映射与撤销时须页对齐。
    /// - `pages`：连续基础页的个数，每页 4096 字节。
    /// - `permissions`：课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
    pub fn oslab_space_map_zeroed_range(space: *mut core::ffi::c_void, va: u64, pages: u64, permissions: u64) -> i32;
    /// 完整预检后复制，成功返回长度；失败不进行前缀复制。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `destination`：容纳完整结果的可写目的区间。
    /// - `user_va`：用户缓冲区起始虚拟地址，在指定地址空间校验。
    /// - `length`：要处理的字节数。
    pub fn oslab_space_copy_in(space: *mut core::ffi::c_void, destination: *mut core::ffi::c_void, user_va: u64, length: u64) -> i64;
    /// 先验证整个用户目的区间可写，再从内核缓冲复制。 成功返回复制字节数，失败返回负 errno，避免写入部分前缀。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `user_va`：用户缓冲区起始虚拟地址，在指定地址空间校验。
    /// - `source`：提供要复制字节的只读源区间。
    /// - `length`：要处理的字节数。
    pub fn oslab_space_copy_out(space: *mut core::ffi::c_void, user_va: u64, source: *const core::ffi::c_void, length: u64) -> i64;
    /// NULL恢复启动根；不同根之间切换须同步TLB。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    pub fn oslab_space_activate(space: *mut core::ffi::c_void) -> i32;
    /// exit或终止异常后回到调用前S根。同根进入/返回不替map/unmap额外刷新TLB。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `entry`：用户入口的虚拟字节地址，须满足指令对齐。
    /// - `sp`：用户初始栈顶虚拟地址，按 16 字节对齐。
    pub fn oslab_space_run(space: *mut core::ffi::c_void, entry: u64, sp: u64) -> i64;
    /// 在正常空间执行并返回实际终态，同根不替unmap补做TLB同步。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `entry`：用户入口的虚拟字节地址，须满足指令对齐。
    /// - `sp`：用户初始栈顶虚拟地址，按 16 字节对齐。
    /// - `out`：接收实际 U 态终止状态和原因的 S 态可写对象。
    pub fn oslab_space_execute(space: *mut core::ffi::c_void, entry: u64, sp: u64, out: *mut OslabUserResult) -> i32;
    // raw brk查询0；非法/失败返回旧break，基础堆按约定立即分配零页。
    /// 为指定用户空间设定初始页对齐的 break。 成功为 0，错误返回负 errno。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `initial`：初始用户堆的页对齐虚拟地址。
    pub fn oslab_space_brk_init(space: *mut core::ffi::c_void, initial: u64) -> i32;
    /// 调整用户堆的字节边界，增长涉及新页时按基础页分配并清零。 请求为零时查询当前边界，成功返回新边界，失败返回旧值。
    ///
    /// - `space`：由内核管理的地址空间句柄。
    /// - `requested`：期望的用户堆右开字节边界，传 0 表示查询。
    pub fn oslab_space_brk(space: *mut core::ffi::c_void, requested: u64) -> u64;
    /// 借用可写镜像，完整校验后发布当前根；失败保持旧根与输入。
    ///
    /// - `image`：调用者持有的可写镜像首地址，借用持续到卸载或换根。
    /// - `bytes`：此次操作的字节数。
    pub fn oslab_minifs_mount(image: *mut core::ffi::c_void, bytes: u64) -> i32;
    /// 在无活动文件操作时卸载，不释放调用者镜像。
    pub fn oslab_minifs_unmount() -> i32;
    /// 文件视图借用至内容修改、换根或卸载。两个输出位置都必须可写；满足此前提时，查找失败返回负 errno，并写回空指针和长度零。
    ///
    /// - `name`：要查找的名称字节。
    /// - `name_bytes`：名称中参与匹配的字节数。
    /// - `file`：接收只读文件视图首址的输出位置。
    /// - `bytes`：接收实际文件字节数的可写位置。
    pub fn oslab_minifs_lookup(name: *const u8, name_bytes: u64, file: *mut *const u8, bytes: *mut u64) -> i32;
    /// 直接从精确ELF字节创建无参任务；成功返回0，通过task发布正ID。
    /// 失败返回负errno，将有效task输出置0并回滚本次资源。
    ///
    /// - `elf`：可读 ELF 文件内容的首地址。
    /// - `bytes`：此次操作的字节数。
    /// - `task`：成功时接收新任务 ID 的可写位置。
    pub fn oslab_task_create(elf: *const u8, bytes: u64, task: *mut u64) -> i32;
    /// 正常运行到真实终态；仍有阻塞任务时不得假装完成。
    pub fn oslab_task_run() -> i32;
    /// 等到目标切离栈/根并完成回收后给出真实状态与原因（1正常、2异常）。
    ///
    /// - `task`：操作目标的任务 ID。
    /// - `status`：接收任务退出状态的可写位置。
    /// - `reason`：接收任务结束原因的可写位置，1 为正常退出，2 为同步异常。
    pub fn oslab_task_join(task: u64, status: *mut i32, reason: *mut u32) -> i32;
    /// 为子任务绑定拥有者的完成队列；子任务终止时投递完成记录。
    ///
    /// - `owner`：持有完成队列的存活任务 ID，必须大于零。
    /// - `queue`：携带槽号和代数的队列句柄。
    /// - `child`：处于可运行状态的子任务 ID。
    pub fn oslab_task_bind_completion(owner: u64, queue: u64, child: u64) -> i32;
    /// S态owner/source=0代表内核IPC，仍占真实16队列槽并遵循正常所有权。
    ///
    /// - `owner`：队列所有者的任务 ID，0 表示 S 态内核自身。
    /// - `queue`：成功时接收新队列句柄的可写位置。
    pub fn oslab_mq_create(owner: u64, queue: *mut u64) -> i32;
    /// 由所有者销毁队列并唤醒等待者，使本代句柄失效。 成功为 0，错误返回负 errno。
    ///
    /// - `owner`：队列所有者的任务 ID，0 表示 S 态内核自身。
    /// - `queue`：携带槽号和代数的队列句柄。
    pub fn oslab_mq_destroy(owner: u64, queue: u64) -> i32;
    /// 将普通字节消息送到现有队列，可唤醒等待该队列的接收者。 成功为 0；非法消息、失效队列或容量不足等以负 errno 报告。
    ///
    /// - `source`：发送者任务 ID，内核作为发送者时填 0。
    /// - `queue`：携带槽号和代数的队列句柄。
    /// - `message`：由发送方提供的消息头、有效长度及普通负载。
    pub fn oslab_mq_send(source: u64, queue: u64, message: *const oslab_abi::oslab_mq_message) -> i32;
}
const _: () = assert!(core::mem::size_of::<OslabMapping>() == 24);

// 构建时固定链接的课程输入目录。目录名指针借用只读内核资源；不能释放或改写。
// count/name/size 用于枚举，copy 将重组后的原始文件复制到调用者可写缓冲。
// 无效索引的 name 返回 null、size 返回 0；copy 成功返回长度，失败返回 -1。
unsafe extern "C" {
    /// 枚举内核随附的只读课程资源目录。 返回目录中可按下标访问的项数。
    pub fn oslab_course_input_count() -> usize;
    /// 查询一项目录资源的逻辑名称。 有效下标返回借用的只读 NUL 结尾名称，越界返回 NULL。
    ///
    /// - `index`：从 0 开始的课程资源目录项下标。
    pub fn oslab_course_input_name(index: usize) -> *const core::ffi::c_char;
    /// 查询原始输入的完整文件长度。 有效项返回字节数，越界返回零。
    ///
    /// - `index`：从 0 开始的课程资源目录项下标。
    pub fn oslab_course_input_size(index: usize) -> usize;
    /// 按目录名称把原始文件字节复制到调用者提供的缓冲。 成功返回实际长度，文件不存在或容量不足时返回 -1。
    ///
    /// - `name`：指向 NUL 结尾的课程目录项名称。
    /// - `destination`：容纳完整结果的可写目的区间。
    /// - `capacity`：缓冲区可容纳的总字节数。
    pub fn oslab_course_input_copy(name: *const core::ffi::c_char, destination: *mut core::ffi::c_void, capacity: usize) -> i64;
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行本组的 4 个公开用例，包括“完整库存活页唯一与对齐”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_4_group_physical_pages_testcase();
    /// PHYS01 完整库存活页唯一与对齐。检查活页不被重复交付。
    pub fn oslab_judge_lab_4_case_phys_unique_testcase();
    /// PHYS02 真实完整库存耗尽。检查完整库存与真正耗尽。
    pub fn oslab_judge_lab_4_case_phys_exhaustion_testcase();
    /// PHYS03 耗尽后唯一空闲页再用。检查回收与再用。
    pub fn oslab_judge_lab_4_case_phys_reuse_testcase();
    /// PHYS04 分配器排除完整保留集合。检查所有保留边界。
    pub fn oslab_judge_lab_4_case_phys_reservations_testcase();
    /// 运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_8_group_message_queue_testcase();
    /// MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。
    pub fn oslab_judge_lab_8_case_mq_fifo_testcase();
    /// 执行C语言变体。MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。
    pub fn oslab_judge_lab_8_case_mq_fifo_c_testcase();
    /// 执行Rust语言变体。MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。
    pub fn oslab_judge_lab_8_case_mq_fifo_rust_testcase();
    /// MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。
    pub fn oslab_judge_lab_8_case_mq_capacity_testcase();
    /// 执行C语言变体。MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。
    pub fn oslab_judge_lab_8_case_mq_capacity_c_testcase();
    /// 执行Rust语言变体。MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。
    pub fn oslab_judge_lab_8_case_mq_capacity_rust_testcase();
    /// MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_testcase();
    /// 执行C语言变体。MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_c_testcase();
    /// 执行Rust语言变体。MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_rust_testcase();
    /// MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_testcase();
    /// 执行C语言变体。MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_c_testcase();
    /// 执行Rust语言变体。MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_rust_testcase();
    /// MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_testcase();
    /// 执行C语言变体。MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_c_testcase();
    /// 执行Rust语言变体。MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_rust_testcase();
    /// MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_testcase();
    /// 执行C语言变体。MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_c_testcase();
    /// 执行Rust语言变体。MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_rust_testcase();
    /// MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_testcase();
    /// 执行C语言变体。MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_c_testcase();
    /// 执行Rust语言变体。MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_rust_testcase();
    /// MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_testcase();
    /// 执行C语言变体。MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_c_testcase();
    /// 执行Rust语言变体。MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_rust_testcase();
    /// 运行本组的 33 个公开用例，包括“创建删除与重复名称”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_9_group_minifs_testcase();
    /// FILE-01 创建删除与重复名称。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_create_delete_testcase();
    /// FILE-02 目录满与删除空位复用。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_capacity_testcase();
    /// FILE-03 整文件覆盖与空覆盖。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_overwrite_testcase();
    /// FILE-04 短容量读取不修改目标。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_short_read_testcase();
    /// FILE-05 坏读取目标返回EFAULT。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_bad_read_pointer_testcase();
    /// FILE-06 坏写入源失败原子性。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_bad_write_pointer_testcase();
    /// FILE-07 过大写先判容量且原文件不变。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_oversized_write_testcase();
    /// FILE-08 名称边界与缺名错误。验证文件操作及失败原子性。
    pub fn oslab_judge_lab_9_case_bad_names_testcase();
    /// MINIFS-IMAGE-01 魔数错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_magic_testcase();
    /// MINIFS-IMAGE-02 版本错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_version_testcase();
    /// MINIFS-IMAGE-03 头长度错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_header_size_testcase();
    /// MINIFS-IMAGE-04 目录项长度错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_entry_size_testcase();
    /// MINIFS-IMAGE-05 名称字段宽度错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_name_width_testcase();
    /// MINIFS-IMAGE-06 目录项数量错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_entry_count_testcase();
    /// MINIFS-IMAGE-07 数据槽容量错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_slot_size_testcase();
    /// MINIFS-IMAGE-08 目录表起点错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_table_offset_testcase();
    /// MINIFS-IMAGE-09 数据起点不一致。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_data_offset_testcase();
    /// MINIFS-IMAGE-10 镜像声明长度错误。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_image_size_testcase();
    /// MINIFS-IMAGE-11 头标志非法。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_bad_flags_testcase();
    /// MINIFS-IMAGE-12 头保留字段非零。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_header_reserved_testcase();
    /// MINIFS-IMAGE-13 另一头保留字段非零。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_header_reserved1_testcase();
    /// MINIFS-IMAGE-14 目录项状态非法。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_entry_state_testcase();
    /// MINIFS-IMAGE-15 已用项名称为空。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_entry_name_length_testcase();
    /// MINIFS-IMAGE-16 目录项保留字段非零。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_entry_reserved_testcase();
    /// MINIFS-IMAGE-17 文件长度超槽容量。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_file_too_large_testcase();
    /// MINIFS-IMAGE-18 名称包含斜杠。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_invalid_name_byte_testcase();
    /// MINIFS-IMAGE-19 名称尾部未清零。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_name_tail_testcase();
    /// MINIFS-IMAGE-20 非法数据槽偏移。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_entry_reserved1_testcase();
    /// MINIFS-IMAGE-21 空闲项含残留字段。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_free_entry_nonzero_testcase();
    /// MINIFS-IMAGE-22 对齐填充非零。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_alignment_padding_testcase();
    /// MINIFS-IMAGE-23 两个已用项名称重复。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_duplicate_name_testcase();
    /// MINIFS-IMAGE-24 镜像截短一字节。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_truncated_image_testcase();
    /// MINIFS-IMAGE-25 镜像多余尾字节。验证单项镜像损坏被拒且保留旧根。
    pub fn oslab_judge_lab_9_case_trailing_image_testcase();
    /// 运行本组的 1 个公开用例，包括“Rust用户库完整文件往返”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_9_group_minifs_interop_testcase();
    /// FILE-09 Rust用户库完整文件往返。检查真正Rust用户facade对学生文件ABI的实际行为。
    pub fn oslab_judge_lab_9_case_Rust_wrapper_roundtrip_testcase();
    /// 执行C语言变体。运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_8_group_message_queue_c_testcase();
    /// 执行Rust语言变体。运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_8_group_message_queue_rust_testcase();
}

/// 创建调用期间借用的参数字节视图；成功前复制进真实用户argv栈。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabArgument {
    /// 调用期间借用的参数字节首址。
    pub bytes: *const u8,
    /// 不含终止 NUL 的参数字节数。
    pub length: u64,
}
unsafe extern "C" {
    /// argc=1..32，非NUL字节参数遵守Arg ABI长度；失败out_task=0。
    ///
    /// - `elf`：可读 ELF 文件内容的首地址。
    /// - `bytes`：此次操作的字节数。
    /// - `argc`：初始参数个数，包含 `argv[0]`。
    /// - `argv`：含 argc 项的内核参数视图数组，每项单独给出首址和长度。
    /// - `out_task`：接收新发布的正任务 ID。
    pub fn oslab_task_create_args(elf: *const u8, bytes: u64, argc: u64,
        argv: *const OslabArgument, out_task: *mut u64) -> i32;
    /// 借用实际空间至join回收，不可destroy；失败保持out_space。
    ///
    /// - `task`：操作目标的任务 ID。
    /// - `out_space`：接收借用的地址空间句柄。
    pub fn oslab_task_address_space(task: u64, out_space: *mut *mut core::ffi::c_void) -> i32;
    /// 正常一个调度回合，yield/阻塞/抢占/exit后回到S调用者。
    pub fn oslab_task_run_once() -> i32;
    /// 0解除前台stdin；非0必须为存活任务，沿用真实输入队列。
    ///
    /// - `task`：操作目标的任务 ID。
    pub fn oslab_task_set_stdin_owner(task: u64) -> i32;
}

// 实验十普通课程入口：前置初始化由调用方完成。
unsafe extern "C" {
    /// APP-ABI-02 实际 argv 复制、子任务退出与完成通知。检查双语言应用启动、参数传递与完整完成记录。
    pub fn oslab_judge_lab_10_case_app_abi_argv_completion_testcase();
    /// APP-ABI-03 前台单字节输入输出与真实退出。检查前台应用读取与输出单字节。
    pub fn oslab_judge_lab_10_case_app_abi_foreground_byte_testcase();
    /// SPAWN-01 多个参数与完成记录。检查启动路径保留多个参数、含空格参数和空串。
    pub fn oslab_judge_lab_10_case_spawn_multi_argv_testcase();
    /// SPAWN-03 非空完成队列拒绝启动。检查已有普通消息的队列不能被绑定为完成队列。
    pub fn oslab_judge_lab_10_case_spawn_queue_empty_testcase();
    /// SPAWN-02 完成队列所有者检查。检查完成队列只有其拥有者能够用于spawn。
    pub fn oslab_judge_lab_10_case_spawn_queue_owner_testcase();
    /// SPAWN-04 前台任务关联期间拒绝再启动。检查一个仍关联子任务的队列不能重复用于spawn。
    pub fn oslab_judge_lab_10_case_spawn_queue_unbound_testcase();
    /// SPAWN-06 重复启动前台任务。检查重复前台启动产生不同任务号，且完成消息仅消费一次。
    pub fn oslab_judge_lab_10_case_spawn_repeated_foreground_testcase();
    /// SPAWN-05 完成预约期间拒绝普通发送。检查完成通知保留期间拒绝普通发送，消费后恢复使用。
    pub fn oslab_judge_lab_10_case_spawn_reserved_send_testcase();
    /// 运行本组的 2 个公开用例，包括“实际 argv 复制、子任务退出与完成通知”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_10_group_app_abi_testcase();
    /// 运行本组的 6 个公开用例，包括“多个参数与完成记录”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_10_group_spawn_testcase();
    /// 运行实验“应用参数、spawn与完成通知”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_10_testcase();
}

// 实验十一文件交互：正常初始化任务、文件、MQ和stdin后调用。
unsafe extern "C" {
    /// SHELL-FILE-01 通过编辑器读写并删除文件。检查 shell 与 editor、cat、rm 组合后，文件字节可完整写入、
    pub fn oslab_judge_lab_11_case_shell_file_roundtrip_testcase();
    /// 运行本组的 1 个公开用例，包括“通过编辑器读写并删除文件”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_11_group_shell_file_testcase();
}

/// C驱动的正常DMA租约。owner/cookie由实现管理，调用者只通过HAL操作。
#[repr(C)]
pub struct OslabVgpuLease {
    /// 平台分配器保存的所有者上下文。
    pub owner: *mut core::ffi::c_void,
    /// 平台用于定位此次 DMA 租约的私有句柄。
    pub cookie: *mut core::ffi::c_void,
    /// 供内核读写的 CPU 虚拟地址。
    pub cpu: *mut core::ffi::c_void,
    /// 从首址起可访问的字节数。
    pub bytes: usize,
    /// 设备使用的 guest 物理地址。
    pub gpa: u64,
}
/// 与工程自带C驱动一致的回调表；不包含评分观察或库存查询。
#[repr(C)]
pub struct OslabVgpuDmaOps {
    /// 按字节长度与对齐要求申请租约，成功后填入输出对象。
    pub allocate: unsafe extern "C" fn(*mut core::ffi::c_void, usize, usize, *mut OslabVgpuLease) -> bool,
    /// 固定租约，防止设备使用期间回收 backing。
    pub pin: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease) -> bool,
    /// 在确认设备停止访问后解除固定。
    pub unpin: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease),
    /// 校验子区间的偏移、长度并输出对应 guest 物理地址。
    pub gpa: unsafe extern "C" fn(*mut core::ffi::c_void, *const OslabVgpuLease, usize, usize, *mut u64) -> bool,
    /// 归还已经解除固定的租约。
    pub release: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease) -> bool,
    /// 等待设备时向平台提供一次短暂停顿的机会。
    pub yield_now: unsafe extern "C" fn(*mut core::ffi::c_void),
}
unsafe extern "C" {
    /// 返回稳定HAL回调表及借用上下文；没有实现时返回空指针且不改输出。
    ///
    /// - `out_context`：接收 DMA 回调使用的借用上下文。
    pub fn oslab_dma_ops(out_context: *mut *mut core::ffi::c_void) -> *const OslabVgpuDmaOps;
    /// 内核实现的设备接缝：返回已发现、持续映射的GPU端点，无设备返回空指针。
    pub fn oslab_gpu_mmio() -> *mut u32;
    /// 以下四个接口由提供库的kernel_session!生成，不需要内核重复实现。
    /// 独占已发现并映射的GPU端点，失败保持out_mmio。
    ///
    /// - `out_mmio`：接收独占的 GPU MMIO 映射基址。
    pub fn oslab_gpu_open(out_mmio: *mut *mut u32) -> i32;
    /// Status和两条QueueReady清零后释放端点；失败保留会话。
    ///
    /// - `mmio`：打开时取得的同一 GPU MMIO 端点。
    pub fn oslab_gpu_close(mmio: *mut u32) -> i32;
    /// 独占端点并初始化显示会话。 成功为 0，占用冲突为 -EBUSY。
    pub fn oslab_display_start() -> i32;
    /// 停止显示，确认复位成功后回收设备借用的资源。 空闲或正常停止为 0，原始会话占用为 -EBUSY，设备停止失败为 -EIO。
    pub fn oslab_display_stop() -> i32;
}

// 普通shell错误恢复，含真实耗尽内存与异常子程序。
unsafe extern "C" {
    /// 运行本组的 4 个公开用例，包括“程序不存在后恢复前台运行”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_11_group_shell_recovery_testcase();
    /// SHELL-RECOVERY-01 程序不存在后恢复前台运行。检查缺失名称导致spawn失败后，shell仍能接收和执行后续命令。
    pub fn oslab_judge_lab_11_case_shell_recovery_missing_file_testcase();
    /// SHELL-RECOVERY-02 非法ELF拒绝后恢复运行。检查非ELF文件拒绝后，没有发布子任务且shell继续运行。
    pub fn oslab_judge_lab_11_case_shell_recovery_bad_elf_testcase();
    /// SHELL-RECOVERY-03 真实内存不足后恢复运行。检查创建任务耗尽内存时完整回滚，并恢复前台命令处理。
    pub fn oslab_judge_lab_11_case_shell_recovery_memory_exhaustion_testcase();
    /// SHELL-RECOVERY-04 子任务异常结束后恢复shell。检查故障子任务的完成消息被消费后，shell恢复前台输入。
    pub fn oslab_judge_lab_11_case_shell_recovery_task_trap_testcase();
}

// 并发综合：纯计算抢占、休眠推进与同VA隔离。
unsafe extern "C" {
    /// CONCURRENT-01 纯计算抢占与地址空间隔离。检查并发任务在相同虚拟地址下保持数据与任务进度隔离。
    pub fn oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase();
    /// 运行本组的 1 个公开用例，包括“纯计算抢占与地址空间隔离”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_11_group_concurrency_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行本组的 2 个公开用例，包括“真实DMA对齐、GPA边界与物理耗尽”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_12_group_dma_testcase();
    /// DMA-01 真实DMA对齐、GPA边界与物理耗尽。正常HAL租约在真实普通页池中的对齐、跨页访问、GPA边界、失败原子性与回收。
    pub fn oslab_judge_lab_12_case_graphics_dma_alignment_translation_oom_testcase();
    /// DMA-02 真实设备借用、完成、U请求与回收。正常设备借用期间租约不能释放，真实完成/复位后解除借用；U显示OOM恢复及复制语义。
    pub fn oslab_judge_lab_12_case_graphics_dma_device_completion_reuse_testcase();
    /// 运行本组的 8 个公开用例，包括“拒绝非法像素格式”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_12_group_frame_boundaries_testcase();
    /// FRAME-05 拒绝非法像素格式。单独验证不支持的像素格式被拒绝。
    pub fn oslab_judge_lab_12_case_graphics_frame_invalid_format_testcase();
    /// FRAME-06 拒绝短缓冲长度。验证帧长度少一个字节也不能被接受。
    pub fn oslab_judge_lab_12_case_graphics_frame_short_length_testcase();
    /// FRAME-07 拒绝长缓冲长度。验证接口要求精确长度，而不是只要求缓冲足够大。
    pub fn oslab_judge_lab_12_case_graphics_frame_long_length_testcase();
    /// FRAME-08 拒绝零宽。验证零宽度不是可提交的空帧。
    pub fn oslab_judge_lab_12_case_graphics_frame_zero_width_testcase();
    /// FRAME-09 拒绝零高。单独验证高度也必须为正。
    pub fn oslab_judge_lab_12_case_graphics_frame_zero_height_testcase();
    /// FRAME-10 拒绝超过最大宽度。单独验证宽度上限 1280。
    pub fn oslab_judge_lab_12_case_graphics_frame_width_over_max_testcase();
    /// FRAME-11 拒绝超过最大高度。单独验证高度上限 720。
    pub fn oslab_judge_lab_12_case_graphics_frame_height_over_max_testcase();
    /// FRAME-12 拒绝不可映射用户区间。在格式、尺寸和长度合法时，验证完整用户可读范围的预检。
    pub fn oslab_judge_lab_12_case_graphics_frame_unmapped_range_testcase();
    /// 运行本组的 7 个公开用例，包括“返回后改写缓冲区仍保留蓝色副本”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_12_group_graphics_workloads_testcase();
    /// FRAME-01 返回后改写缓冲区仍保留蓝色副本。检查显示 syscall 已复制用户帧，而非延后读取用户缓冲。
    pub fn oslab_judge_lab_12_case_graphics_frame_solid_copy_testcase();
    /// FRAME-02 完整黑白方格帧。检查二维像素位置、stride 和边界处理。
    pub fn oslab_judge_lab_12_case_graphics_frame_checkerboard_testcase();
    /// FRAME-03 最小逻辑帧与设备边缘扩展。检查最小合法帧及设备 scanout 尺寸适配。
    pub fn oslab_judge_lab_12_case_graphics_frame_minimum_testcase();
    /// FRAME-04 最大帧的完整边界和内部像素。检查最大帧尺寸、边界和像素内容。
    pub fn oslab_judge_lab_12_case_graphics_frame_maximum_border_testcase();
    /// INPUT-01 空读保留输出并观察独立任务进展。空队列立即返回，完整输出缓冲保持，并不阻止其他任务。
    pub fn oslab_judge_lab_12_case_graphics_input_empty_testcase();
    /// INPUT-02 真实键盘按下释放完整更新。准确返回真实A按下/释放及批次尾记录。
    pub fn oslab_judge_lab_12_case_graphics_input_keyboard_a_press_release_testcase();
    /// INPUT-03 真实FIFO溢出与新更新恢复。真实64记录FIFO溢出后准确恢复。
    pub fn oslab_judge_lab_12_case_graphics_input_overflow_recover_testcase();
    /// 运行本组的 1 个公开用例，包括“固定ROM真实加载显示与按键响应”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_12_group_mgba_testcase();
    /// MGBA-01 固定ROM真实加载显示与按键响应。真实mGBA加载并执行课程ARM ROM，显示和键盘状态形成蓝/红/蓝反馈。
    pub fn oslab_judge_lab_12_case_graphics_mgba_rom_load_display_input_testcase();
    /// 运行本组的 6 个公开用例，包括“真实U只读与NX权限”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_4_group_sv39_testcase();
    /// 运行实验四 Sv39 组的用户 ABI 阶段，需具备真实的用户缓冲读写与等待能力。
    pub fn oslab_judge_lab_4_group_sv39_abi_testcase();
    /// SV39-01 真实U只读与NX权限。检查读取、写入和取指权限。
    pub fn oslab_judge_lab_4_case_vm_permissions_testcase();
    /// SV39-02 独立地址空间与内核隔离。检查两根与S-only隔离。
    pub fn oslab_judge_lab_4_case_vm_isolation_testcase();
    /// SV39-03 热翻译撤销与重映射。检查活跃root撤销立即生效。
    pub fn oslab_judge_lab_4_case_vm_revoke_testcase();
    /// SV39-04 销毁回收与旧映射失效。检查真实回收与新空间隔离。
    pub fn oslab_judge_lab_4_case_vm_destroy_testcase();
    /// SV39-05 范围映射OOM原子回滚。检查既有路径与新路径的映射事务在真实OOM后，旧映射保持且不新增页资源损失。
    pub fn oslab_judge_lab_4_case_vm_rollback_testcase();
    /// SV39-06 跨页copy与非法范围原子拒绝。检查完整预检与非连续PA复制。
    pub fn oslab_judge_lab_4_case_vm_bad_pointer_testcase();
    /// 从用户态传入跨页或无权访问的缓冲，检查系统调用在错误路径上保留数据。
    pub fn oslab_judge_lab_4_case_vm_bad_pointer_abi_testcase();
    /// 运行本组的 15 个公开用例，包括“C ELF 单任务装载与保护”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_5_group_loader_testcase();
    /// ELF-LOAD-01 C ELF 单任务装载与保护。检查有效 C ELF 完成加载、U 态运行和正常退出。
    pub fn oslab_judge_lab_5_case_elf_load_c_testcase();
    /// ELF-LOAD-02 Rust ELF 单任务装载与保护。检查有效 Rust ELF 完成加载、U 态运行和正常退出。
    pub fn oslab_judge_lab_5_case_elf_load_rust_testcase();
    /// ELF-LOAD-03 缺少节表仍按程序头装载。检查有效 ELF 缺少 section-header table 时仍能加载运行。
    pub fn oslab_judge_lab_5_case_elf_sectionless_testcase();
    /// ELF-LOAD-04 损坏无关节表不影响装载。检查无关且越界的 section-header 元数据不会阻止有效 program header 装载。
    pub fn oslab_judge_lab_5_case_elf_section_poisoned_testcase();
    /// ELF-LOAD-05 ELF头截断。检查文件头不完整时 loader 拒绝输入且不创建任务。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_header_testcase();
    /// ELF-LOAD-06 程序头表截断。检查 program-header table 不完整时 loader 会拒绝。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_phdr_testcase();
    /// ELF-LOAD-07 装载段文件字节截断。检查 PT_LOAD 声明范围超过文件内容时 loader 会拒绝。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_segment_testcase();
    /// ELF-LOAD-08 段内存范围溢出。检查 loader 拒绝溢出的 PT_LOAD 内存范围。
    pub fn oslab_judge_lab_5_case_elf_reject_range_overflow_testcase();
    /// ELF-LOAD-09 页取整后装载段重叠。检查 loader 拒绝覆盖相同虚拟页的 load segments。
    pub fn oslab_judge_lab_5_case_elf_reject_overlapping_loads_testcase();
    /// ELF-LOAD-10 入口不在可执行段。检查 ELF entry 必须落在可执行段中。
    pub fn oslab_judge_lab_5_case_elf_reject_entry_nonexec_testcase();
    /// ELF-LOAD-11 非RISC-V机器类型。检查 loader 拒绝其他机器类型的 ELF。
    pub fn oslab_judge_lab_5_case_elf_reject_wrong_machine_testcase();
    /// ELF-LOAD-12 拒绝解释器程序头。检查 loader 拒绝动态解释器段。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_interp_testcase();
    /// ELF-LOAD-13 拒绝动态程序头。检查 loader 拒绝动态链接段。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_dynamic_testcase();
    /// ELF-LOAD-14 拒绝TLS程序头。检查 loader 拒绝线程本地存储段。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_tls_testcase();
    /// ELF-LOAD-15 拒绝未知程序头。检查 loader 拒绝未知 program-header 类型。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_unknown_testcase();
    /// 运行本组的 4 个公开用例，包括“ELF中途耗尽后完整回滚”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_5_group_recovery_testcase();
    /// ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_testcase();
    /// 执行C语言变体。ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_C_testcase();
    /// 执行Rust语言变体。ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_Rust_testcase();
    /// ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。
    pub fn oslab_judge_lab_5_case_elf_load_repeat_testcase();
    /// ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_testcase();
    /// 执行C语言变体。ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_C_testcase();
    /// 执行Rust语言变体。ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_Rust_testcase();
    /// ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_testcase();
    /// 执行C语言变体。ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_C_testcase();
    /// 执行Rust语言变体。ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_Rust_testcase();
    /// 运行实验“用户ELF校验、装载与恢复”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_5_testcase();
    /// 运行实验“图形、输入、DMA与mGBA”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_12_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行实验“物理页、Sv39与地址空间隔离”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_4_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行本组的 5 个公开用例，包括“重复启动与安全回收”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_11_group_lifecycle_testcase();
    /// LIFECYCLE-01 重复启动与安全回收。验证九次唯一任务与完整一次性完成。
    pub fn oslab_judge_lab_11_case_lifecycle_repeated_spawn_testcase();
    /// LIFECYCLE-02 提前退出后保留唯一完成记录。验证退出早于接收仍保留通知。
    pub fn oslab_judge_lab_11_case_lifecycle_early_exit_testcase();
    /// LIFECYCLE-03 删除队列取消通知但保留子任务。删除只取消通知而不杀子任务。
    pub fn oslab_judge_lab_11_case_lifecycle_delete_cancel_testcase();
    /// LIFECYCLE-04 所有者退出后的通知取消。owner退出清关联且不终止child。
    pub fn oslab_judge_lab_11_case_lifecycle_owner_exit_testcase();
    /// LIFECYCLE-05 任务结束后资源恢复。真实资源容量恢复而不读取私有任务表。
    pub fn oslab_judge_lab_11_case_lifecycle_resource_baseline_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行本组的 5 个公开用例，包括“字节break与整页撤销”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_6_group_brk_testcase();
    /// BRK-01 字节break与整页撤销。检查 break 可按字节增长/缩小，并在页边界正确分配和释放。
    pub fn oslab_judge_lab_6_case_brk_byte_page_testcase();
    /// BRK-02 brk下界上界与失败原子性。检查无效 break 请求不会越界或部分改变 heap。
    pub fn oslab_judge_lab_6_case_brk_bounds_testcase();
    /// BRK-03 brk部分增长失败回滚。检查 heap 扩展中途缺少物理页时原子回滚。
    pub fn oslab_judge_lab_6_case_brk_oom_rollback_testcase();
    /// BRK-04 跨页用户write与失败无部分输出。检查跨页用户缓冲区读写与截断/溢出错误处理。
    pub fn oslab_judge_lab_6_case_brk_user_buffer_testcase();
    /// BRK-05 回收heap页复用并整页清零。检查 task 退出会释放 heap 页，复用该页时清零。
    pub fn oslab_judge_lab_6_case_brk_exit_hygiene_testcase();
    /// 运行本组的 7 个公开用例，包括“计算任务完成前被抢占”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_7_group_scheduler_testcase();
    /// SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。
    pub fn oslab_judge_lab_7_case_sched_preempt_testcase();
    /// 执行C语言变体。SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。
    pub fn oslab_judge_lab_7_case_sched_preempt_C_testcase();
    /// 执行Rust语言变体。SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。
    pub fn oslab_judge_lab_7_case_sched_preempt_Rust_testcase();
    /// SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。
    pub fn oslab_judge_lab_7_case_sched_rr_testcase();
    /// 执行C语言变体。SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。
    pub fn oslab_judge_lab_7_case_sched_rr_C_testcase();
    /// 执行Rust语言变体。SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。
    pub fn oslab_judge_lab_7_case_sched_rr_Rust_testcase();
    /// SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。
    pub fn oslab_judge_lab_7_case_sched_sleep_testcase();
    /// 执行C语言变体。SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。
    pub fn oslab_judge_lab_7_case_sched_sleep_C_testcase();
    /// 执行Rust语言变体。SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。
    pub fn oslab_judge_lab_7_case_sched_sleep_Rust_testcase();
    /// SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。
    pub fn oslab_judge_lab_7_case_sched_idle_testcase();
    /// 执行C语言变体。SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。
    pub fn oslab_judge_lab_7_case_sched_idle_C_testcase();
    /// 执行Rust语言变体。SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。
    pub fn oslab_judge_lab_7_case_sched_idle_Rust_testcase();
    /// SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。
    pub fn oslab_judge_lab_7_case_sched_input_wait_testcase();
    /// 执行C语言变体。SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。
    pub fn oslab_judge_lab_7_case_sched_input_wait_C_testcase();
    /// 执行Rust语言变体。SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。
    pub fn oslab_judge_lab_7_case_sched_input_wait_Rust_testcase();
    /// SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。
    pub fn oslab_judge_lab_7_case_sched_isolation_testcase();
    /// 执行C语言变体。SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。
    pub fn oslab_judge_lab_7_case_sched_isolation_C_testcase();
    /// 执行Rust语言变体。SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。
    pub fn oslab_judge_lab_7_case_sched_isolation_Rust_testcase();
    /// SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。
    pub fn oslab_judge_lab_7_case_sched_reclaim_testcase();
    /// 执行C语言变体。SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。
    pub fn oslab_judge_lab_7_case_sched_reclaim_C_testcase();
    /// 执行Rust语言变体。SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。
    pub fn oslab_judge_lab_7_case_sched_reclaim_Rust_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行实验“完整系统、shell与持续运行”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_11_testcase();
}

// 已迁移测试用例组与单个测试用例的普通调用，由学生内核选择执行时机。
unsafe extern "C" {
    /// 运行本组的 5 个公开用例，包括“长时场景内存不足回滚与恢复”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_11_group_soak_testcase();
    /// SOAK-01 长时场景内存不足回滚与恢复。检查真实不足及归还后恢复。
    pub fn oslab_judge_lab_11_case_soak_exhaustion_rollback_and_recovery_testcase();
    /// SOAK-02 长时重复运行C子任务。检查C重复启动、准确消息与队列清理。
    pub fn oslab_judge_lab_11_case_soak_repeated_c_testcase();
    /// SOAK-03 长时重复运行Rust子任务。检查Rust重复启动及同一ABI。
    pub fn oslab_judge_lab_11_case_soak_repeated_rust_testcase();
    /// SOAK-04 长时运行后缺失程序恢复。检查长负载后缺项恢复与真实后续cat。
    pub fn oslab_judge_lab_11_case_soak_missing_entry_recovery_testcase();
    /// SOAK-05 同次长时运行资源基线恢复。检查同一shell持有时实际可再分配容量。
    pub fn oslab_judge_lab_11_case_soak_same_run_resource_baseline_testcase();
}

// 重复装载的独立语言入口，均正常返回。
unsafe extern "C" {
    /// 执行C语言变体。ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。
    pub fn oslab_judge_lab_5_case_elf_load_repeat_C_testcase();
    /// 执行Rust语言变体。ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。
    pub fn oslab_judge_lab_5_case_elf_load_repeat_Rust_testcase();
}

// 用户堆、调度、消息和文件分别按实验调用。
unsafe extern "C" {
    /// 运行实验“用户堆与brk”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_6_testcase();
    /// 运行实验“任务调度、阻塞与唤醒”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_7_testcase();
    /// 运行实验“消息队列”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_8_testcase();
    /// 运行实验“MiniFS文件系统”的公开测试，全部返回后继续原内核流程。
    pub fn oslab_judge_lab_9_testcase();
    /// 运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_10_group_completion_testcase();
    /// 执行C语言变体。运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_10_group_completion_c_testcase();
    /// 执行Rust语言变体。运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。
    pub fn oslab_judge_lab_10_group_completion_rust_testcase();
}
