//! 在 `oslab_main` 里接入课程提供的测试。
//!
//! 以串口为例，`unsafe { lab_api::oslab_judge_lab_1_testcase() }` 跑整章。
//! 只想发一个 A 时，用 `oslab_judge_lab_1_case_uart_tx_single_testcase`。
//! 调用前要准备好相应功能。测试返回后可以继续运行自己的程序。
//! `make judge` 菜单只决定给哪些用例判分。
//!
//! 在本文件里搜用例名即可找到对应入口。有两种调用语言时，
//! 不带语言后缀的入口一次跑完 C 和 Rust，带后缀的入口用于分步调试。
//!
//! `extern "C"` 说明调用约定。内存、任务、文件系统、消息队列等函数
//! 由我们在 `src` 中实现。课程同时提供只读输入目录、设备驱动和测试入口。
//! 调用带指针的函数时，确保内核对象在借用期间有效，可写输出满足对齐和容量要求。

/// 用户程序从 `oslab_space_execute` 返回时留下的 16 字节结果。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabUserResult {
    /// 正常退出时保留完整参数。出错时为负错误码。
    pub status: i64,
    /// 1 表示退出，2 表示同步异常。
    pub reason: u64,
}

/// 查询一个用户虚拟地址所得的映射。权限在这里使用课程定义的四个位。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabMapping {
    /// 对应字节的物理地址，包含页内偏移。
    pub physical: u64,
    /// R、W、X、U 的组合。写入硬件页表前还要换算。
    pub permissions: u64,
    /// 该叶项映射的字节数。普通用户页为 4096。
    pub page_bytes: u64,
}
const _: () = assert!(core::mem::size_of::<OslabMapping>() == 24);

/// 允许读。
pub const OSLAB_MEM_READ: u64 = 1;
/// 允许写。Sv39 中可写页也必须可读。
pub const OSLAB_MEM_WRITE: u64 = 2;
/// 允许取指。
pub const OSLAB_MEM_EXEC: u64 = 4;
/// 允许用户态访问。
pub const OSLAB_MEM_USER: u64 = 8;

/// 创建带参数的任务时借给内核的一段 UTF-8 字节。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OslabArgument {
    /// 内容不含 NUL。只在 `length` 非零时读取。
    pub bytes: *const u8,
    /// 按字节计。复制到用户栈时，内核另补一个 NUL。
    pub length: u64,
}

// 物理页和用户地址空间
unsafe extern "C" {
    /// 从普通页池取一页。成功写出页首物理地址。没有空闲页时返回 `-12`，保留调用前的值。
    pub fn oslab_page_alloc(physical: *mut u64) -> i32;
    /// 归还手里的普通页。地址未对齐、已归还、属于保留区或已交给地址空间，都返回 `-22`。
    pub fn oslab_page_free(physical: u64) -> i32;
    /// 创建一个私有地址空间，写出句柄。内核的代码、栈和设备仍需可达。
    pub fn oslab_space_create(space: *mut *mut core::ffi::c_void) -> i32;
    /// 切到别的根页表后再销毁空间。活动的空间返回 `-16`，不能回收共享页。
    pub fn oslab_space_destroy(space: *mut core::ffi::c_void) -> i32;
    /// 把一页交给这个空间。已有映射（含 RTC、UART 保留页）返回 `-17`，页仍归调用者。
    pub fn oslab_space_map(
        space: *mut core::ffi::c_void,
        va: u64,
        pa: u64,
        permissions: u64,
    ) -> i32;
    /// 撤销映射，写出交还给调用者的页首物理地址。查不到映射返回 `-2`。
    pub fn oslab_space_unmap(space: *mut core::ffi::c_void, va: u64, physical: *mut u64) -> i32;
    /// 查一个用户地址对应的物理地址、权限和页长。地址可以指向页中间，失败保留原输出。
    pub fn oslab_space_lookup(
        space: *mut core::ffi::c_void,
        va: u64,
        mapping: *mut OslabMapping,
    ) -> i32;
    /// 一次映射连续的虚拟页。中途失败要撤销本次新增的映射，归还数据页和页表页。
    pub fn oslab_space_map_zeroed_range(
        space: *mut core::ffi::c_void,
        va: u64,
        pages: u64,
        permissions: u64,
    ) -> i32;
    /// 把用户空间的字节读到内核。成功返回长度，失败时内核缓冲区的内容不变。
    pub fn oslab_space_copy_in(
        space: *mut core::ffi::c_void,
        destination: *mut core::ffi::c_void,
        user_va: u64,
        length: u64,
    ) -> i64;
    /// 把内核缓冲区写到用户空间。先检查所有页能否写，后半段无效时前半段也不能改。
    pub fn oslab_space_copy_out(
        space: *mut core::ffi::c_void,
        user_va: u64,
        source: *const core::ffi::c_void,
        length: u64,
    ) -> i64;
    /// 切换地址空间。传空指针回到启动页表。根不变时保留已有地址翻译。
    pub fn oslab_space_activate(space: *mut core::ffi::c_void) -> i32;
    /// 从 `entry` 进入用户态，直到退出或发生同步异常。进入后返回 0，由 `out` 给出结果。进入前失败则返回负错误码，保留 `out`。
    pub fn oslab_space_execute(
        space: *mut core::ffi::c_void,
        entry: u64,
        sp: u64,
        out: *mut OslabUserResult,
    ) -> i32;
}

// 创建任务、调度和回收
unsafe extern "C" {
    /// 按 `argc = 0` 装入 ELF。成功写出本次开机未用过的正任务号，失败把有效输出清零。
    /// 装载段触及 RTC 或 UART 的保留页属于 ELF 格式错误，返回 `-8`。
    pub fn oslab_task_create(elf: *const u8, bytes: u64, task: *mut u64) -> i32;
    /// 把 1 到 32 个参数复制到新任务栈上，包括调用者提供的 `argv[0]`。创建失败把有效输出清零。
    pub fn oslab_task_create_args(
        elf: *const u8,
        bytes: u64,
        argc: u64,
        argv: *const OslabArgument,
        out_task: *mut u64,
    ) -> i32;
    /// 在调度回合之间借用任务的地址空间，不可自行销毁。每次调度后重新查询，回收后返回 `-2`。失败保留原输出。
    pub fn oslab_task_address_space(task: u64, out_space: *mut *mut core::ffi::c_void) -> i32;
    /// 调度一次。任务让出、等待、被抢占或结束时回到调用处。
    pub fn oslab_task_run_once() -> i32;
    /// 调度至所有任务结束。就绪队列为空时，可能还有任务在等待时钟或输入。
    pub fn oslab_task_run() -> i32;
    /// 等指定任务结束并回收。原因 1 表示正常退出，状态取退出值的低 8 位。原因 2 表示用户异常。失败保留两个输出。
    pub fn oslab_task_join(task: u64, status: *mut i32, reason: *mut u32) -> i32;
    /// 指定一个存活任务接收前台输入。传 0 解除指定。
    pub fn oslab_task_set_stdin_owner(task: u64) -> i32;
}

// MiniFS 和用户堆
unsafe extern "C" {
    /// 验证整张 MiniFS 镜像后换根。借用可写镜像直到卸载或换根，失败时原根可继续使用。
    pub fn oslab_minifs_mount(image: *mut core::ffi::c_void, bytes: u64) -> i32;
    /// 解除借用，镜像内存仍归调用者。
    pub fn oslab_minifs_unmount() -> i32;
    /// 先查名称和参数，无效返回 -22。名称有效但未挂载或找不到文件，返回 -2。
    /// 成功借出文件内容和长度，文件修改、换根或卸载时失效。失败把两个有效输出写成空指针和 0。
    pub fn oslab_minifs_lookup(
        name: *const u8,
        name_bytes: u64,
        file: *mut *const u8,
        bytes: *mut u64,
    ) -> i32;
    /// 记下按页对齐的堆起点，先不分配页。重复初始化返回 `-17`。
    pub fn oslab_space_brk_init(space: *mut core::ffi::c_void, initial: u64) -> i32;
    /// 传 0 查询堆尾。调整成功返回新堆尾，失败返回原值。空间不存在或未初始化时返回 0。
    pub fn oslab_space_brk(space: *mut core::ffi::c_void, requested: u64) -> u64;
}

// 消息与子任务完成通知
unsafe extern "C" {
    /// 为存活任务建队列，写出带代次的完整队列号。0 号所有者表示内核。失败把有效输出清零。
    pub fn oslab_mq_create(owner: u64, queue: *mut u64) -> i32;
    /// 以所有者身份删除队列。等在这个队列上的接收者要被唤醒，旧队列号不再有效。
    pub fn oslab_mq_destroy(owner: u64, queue: u64) -> i32;
    /// 把一条普通消息放到队尾。`source` 为 0 表示来自内核，非零时必须是存活任务号。
    pub fn oslab_mq_send(
        source: u64,
        queue: u64,
        message: *const oslab_abi::oslab_mq_message,
    ) -> i32;
    /// 把子任务的完成通知交给父任务的队列。队列删除时取消通知，子任务继续运行。
    pub fn oslab_task_bind_completion(owner: u64, queue: u64, child: u64) -> i32;
}

// 课程对象提供的只读输入目录
unsafe extern "C" {
    /// 课程只读输入目录中的文件数，下标从 0 开始。
    pub fn oslab_course_input_count() -> usize;
    /// 借用以 NUL 结尾的文件名。下标越界返回空指针。
    pub fn oslab_course_input_name(index: usize) -> *const core::ffi::c_char;
    /// 目录中这一项的字节数。下标越界返回 0。
    pub fn oslab_course_input_size(index: usize) -> usize;
    /// 按以 NUL 结尾的名称复制整份输入。成功返回长度，名称不存在、参数无效或空间不足返回 `-1`。数据可能是故意写错的 ELF 或 MiniFS。
    pub fn oslab_course_input_copy(
        name: *const core::ffi::c_char,
        destination: *mut core::ffi::c_void,
        capacity: usize,
    ) -> i64;
}

/// 一段可供设备访问的连续内存。归还后，先前的租约及其副本都失效。
#[repr(C)]
pub struct OslabVgpuLease {
    /// 识别租约的所有者。
    pub owner: *mut core::ffi::c_void,
    /// 与 owner 一起区分同一张页先后两次分配得到的租约。
    pub cookie: *mut core::ffi::c_void,
    /// CPU 访问缓冲区时使用的内核虚拟地址。
    pub cpu: *mut core::ffi::c_void,
    /// 申请时的字节数，不包含取整到页边界时多出的部分。
    pub bytes: usize,
    /// 供设备使用的起始物理地址。
    pub gpa: u64,
}

/// `lib/virtio/kernel_hal.rs` 通过这张表向内核申请 DMA 内存。
/// 每个回调的第一个参数都是 `oslab_dma_ops` 一同借出的上下文。
#[repr(C)]
pub struct OslabVgpuDmaOps {
    /// 按字节数和对齐要求申请连续页。成功交付指向已清零内存的租约，失败保留输出。
    pub allocate:
        unsafe extern "C" fn(*mut core::ffi::c_void, usize, usize, *mut OslabVgpuLease) -> bool,
    /// 在通知设备之前固定这些页。
    pub pin: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease) -> bool,
    /// 确认设备不再访问后，解除固定。
    pub unpin: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease),
    /// 按偏移和长度查询设备地址。检查租约、非空区间、加法和边界，失败保留输出。
    pub gpa: unsafe extern "C" fn(
        *mut core::ffi::c_void,
        *const OslabVgpuLease,
        usize,
        usize,
        *mut u64,
    ) -> bool,
    /// 归还租约。已失效、属于别人或设备仍在用时返回 false。
    pub release: unsafe extern "C" fn(*mut core::ffi::c_void, *mut OslabVgpuLease) -> bool,
    /// 驱动轮询时短暂停顿。调用处不一定能切换任务。
    pub yield_now: unsafe extern "C" fn(*mut core::ffi::c_void),
}

// 设备映射和 DMA。前两项由内核实现，后四项由 kernel_session! 宏生成。
unsafe extern "C" {
    /// 返回已经映入内核的 GPU 寄存器窗口。不提供设备时返回空指针。
    pub fn oslab_gpu_mmio() -> *mut u32;
    /// 借出 DMA 回调表及上下文。尚未实现时返回空指针，保留 `out_context`。
    pub fn oslab_dma_ops(out_context: *mut *mut core::ffi::c_void) -> *const OslabVgpuDmaOps;
    /// 独占已经复位的 GPU。成功写出寄存器地址，失败保留原输出。
    pub fn oslab_gpu_open(out_mmio: *mut *mut u32) -> i32;
    /// 用借到的同一地址交还 GPU。设备和两个队列都完成复位后才能关闭。
    pub fn oslab_gpu_close(mmio: *mut u32) -> i32;
    /// 启动显示服务。GPU 已被占用时返回 `-16`。
    pub fn oslab_display_start() -> i32;
    /// 等设备停止后释放缓冲区。未启动时也返回 0。复位失败时保留设备可能还会用到的页。
    pub fn oslab_display_stop() -> i32;
}

// 实验一　串口收发
unsafe extern "C" {
    /// 先接好 put、try_get 和 flush。发送结束后，接收端也要能分清空闲和字节 0。
    pub fn oslab_judge_lab_1_testcase();

    /// 依次发一个字节、短文和长文，再试空轮询、单个字符和连续输入。
    pub fn oslab_judge_lab_1_group_uart_testcase();
    /// UART-01 · uart.tx.single　发送 65 并排空串口，只应收到一个字节 0x41。
    pub fn oslab_judge_lab_1_case_uart_tx_single_testcase();
    /// UART-02 · uart.tx.ordered　发送一行大小写字母和数字，末尾只有一个 LF。
    pub fn oslab_judge_lab_1_case_uart_tx_ordered_testcase();
    /// UART-03 · uart.tx.long　逐字节比较 10496 字节，检查最后一次 flush 能否返回。
    pub fn oslab_judge_lab_1_case_uart_tx_long_testcase();
    /// UART-04 · uart.rx.empty　没有按键时连续读八次，每次都应立即返回 -1。
    pub fn oslab_judge_lab_1_case_uart_rx_empty_testcase();
    /// UART-05 · uart.rx.once　送入 R，第一次读得 82，下一次读得 -1。
    pub fn oslab_judge_lab_1_case_uart_rx_once_testcase();
    /// UART-06 · uart.rx.ordered　依次送入四个字母，每次取走以后再读都应得到 -1。
    pub fn oslab_judge_lab_1_case_uart_rx_ordered_testcase();
}

// 实验二　外部函数、固件、内核堆和平台
unsafe extern "C" {
    /// 从外部函数到平台边界，一共 11 项自测。完成回调练习后可换一组数自己验算。
    pub fn oslab_judge_lab_2_testcase();

    /// 练习外部调用、回调和资源访问。分配内核堆对象后，还会检查中断开关的状态。
    pub fn oslab_judge_lab_2_group_practice_testcase();
    /// interfaces.direct　调用另一个目标文件里的加法函数，7 加 5 得 12。
    pub fn oslab_judge_lab_2_case_interfaces_direct_testcase();
    /// interfaces.callback　外部函数把 8 交给回调，收到 24 后返回 26。回调只执行一次。
    pub fn oslab_judge_lab_2_case_interfaces_callback_testcase();
    /// interfaces.resource-boundaries　从链接符号读出各资源区的起点、已用长度和预留容量。
    pub fn oslab_judge_lab_2_case_interfaces_resource_boundaries_testcase();
    /// heap.allocate-read　在 16 MiB 堆上分配 97、193、4097 字节，核对对齐和写入的字节。
    pub fn oslab_judge_lab_2_case_heap_allocate_read_testcase();
    /// heap.invalid-preserve　拒绝不合法的请求，检查先前分配的三个对象是否完好。
    pub fn oslab_judge_lab_2_case_heap_invalid_preserve_testcase();
    /// heap.exhaust-preserve　逐块申请并写满 1 MiB，直到再也分不出来，再读回已有对象。
    pub fn oslab_judge_lab_2_case_heap_exhaust_preserve_testcase();
    /// heap.release-reuse　先归还一块 1 MiB 的内存再申请。最后归还所有对象，照原来的大小和数量再试一次。
    pub fn oslab_judge_lab_2_case_heap_release_reuse_testcase();
    /// heap.restore-sie　分别打开和关闭 SIE，查询、分配和释放后都应保留原值。
    pub fn oslab_judge_lab_2_case_heap_restore_sie_testcase();

    /// 对照平台常量和链接地址，判断一整页能否分配。这里还用不到页分配器。
    pub fn oslab_judge_lab_2_group_platform_testcase();
    /// platform.constants　对照 C、Rust 中的 13 个平台常量。
    pub fn oslab_judge_lab_2_case_platform_constants_testcase();
    /// platform.boundaries　按整页判断七个地址在保留区、普通页池还是 RAM 之外。
    pub fn oslab_judge_lab_2_case_platform_boundaries_testcase();
    /// platform.reservations　核对 11 段保留区的顺序和边界，算出剩余的普通页数。
    pub fn oslab_judge_lab_2_case_platform_reservations_testcase();
}

// 实验三　陷阱、时钟与用户态
unsafe extern "C" {
    /// 先做实验三的时钟练习和实验四的私有页表，再运行这六个用户程序。
    pub fn oslab_judge_lab_3_testcase();

    /// 分别观察寄存器、返回地址、异常原因、未知系统调用、连续调用和时钟中断。
    pub fn oslab_judge_lab_3_group_trap_testcase();
    /// TRAP-01 · trap.registers　未知系统调用返回后，只有 a0 改为 -38，其余寄存器原样保留。
    pub fn oslab_judge_lab_3_case_trap_registers_testcase();
    /// TRAP-02 · trap.sepc　紧跟 ecall 的加法执行一次，t0 从 290 加到 291。
    pub fn oslab_judge_lab_3_case_trap_sepc_testcase();
    /// TRAP-03 · trap.scause　程序读地址 0 时终止，后面的指令没有改写第二个数。
    pub fn oslab_judge_lab_3_case_trap_scause_testcase();
    /// TRAP-04 · trap.bad-syscall　用户程序收到 -38 后加 45，以 7 退出。
    pub fn oslab_judge_lab_3_case_trap_bad_syscall_testcase();
    /// TRAP-05 · trap.continuous　连续三次 ecall，每次返回都留下标记，最后以 0x1234 退出。
    pub fn oslab_judge_lab_3_case_trap_continuous_testcase();
    /// TRAP-06 · trap.s-timer　时钟打断用户程序，返回后仍要算完两千万次循环。
    pub fn oslab_judge_lab_3_case_trap_s_timer_testcase();
}

// 实验四　物理页、Sv39 和地址空间隔离
unsafe extern "C" {
    /// 先让 40925 张普通页全部空闲。整章还要用到实验七的输入等待，分步练习时请选下面的分组入口。
    pub fn oslab_judge_lab_4_testcase();

    /// 用 C 和 Rust 依次分完并归还普通页。请在第一次创建地址空间之前调用。
    pub fn oslab_judge_lab_4_group_physical_pages_testcase();
    /// PHYS01 · phys.unique　取走全部普通页，检查页首地址不重复、按 4096 字节对齐。
    pub fn oslab_judge_lab_4_case_phys_unique_testcase();
    /// PHYS02 · phys.exhaustion　最后一次申请应返回 -12。事先写入地址变量的 123 应保持不变。
    pub fn oslab_judge_lab_4_case_phys_exhaustion_testcase();
    /// PHYS03 · phys.reuse　拿完普通页再还一张，下一次申请只能取到这一张。
    pub fn oslab_judge_lab_4_case_phys_reuse_testcase();
    /// PHYS04 · phys.reservations　分出的页不能落入保留区。归还未对齐的地址、保留页或已经归还的页，应返回 -22。
    pub fn oslab_judge_lab_4_case_phys_reservations_testcase();

    /// 实验四的六项内核检查。先做完实验三的用户态往返，读写系统调用可以稍后补。
    pub fn oslab_judge_lab_4_group_sv39_testcase();
    /// 实验七后单独运行 vm.bad-pointer 的两种用户程序，核对 read、write 经过的地址和字节。
    pub fn oslab_judge_lab_4_group_sv39_abi_testcase();
    /// SV39-01 · vm.permissions　用户先把 65 改成 66。改映为只读以后仍能读到 66，写入和取指都应异常结束。
    pub fn oslab_judge_lab_4_case_vm_permissions_testcase();
    /// SV39-02 · vm.isolation　两个空间各自读到 65 和 66，不能读另一空间独有的页或内核专用页。
    pub fn oslab_judge_lab_4_case_vm_isolation_testcase();
    /// SV39-03 · vm.revoke　让用户读到 65，撤销映射后应读不到，重新映射后读到 66。
    pub fn oslab_judge_lab_4_case_vm_revoke_testcase();
    /// SV39-04 · vm.destroy　销毁 A 后页数恢复，新建的 B 查不到 A 原来的映射。
    pub fn oslab_judge_lab_4_case_vm_destroy_testcase();
    /// SV39-05 · vm.rollback　两次多页映射都应返回 -12。检查旧数据、新地址和剩余页数。
    pub fn oslab_judge_lab_4_case_vm_rollback_testcase();
    /// SV39-06 · vm.bad-pointer　内核部分。跨页读写 ABCD，检查缺页、只读、地址溢出时哪些字节必须保持不变。
    pub fn oslab_judge_lab_4_case_vm_bad_pointer_testcase();
    /// SV39-06 · vm.bad-pointer　输入 PQ。把 Q 读入只读页会失败。换成可写缓冲区，应该还能读到 Q。
    pub fn oslab_judge_lab_4_case_vm_bad_pointer_abi_testcase();
}

// 实验五　装入和运行 ELF
unsafe extern "C" {
    /// 准备好用户地址空间、exit 和 write。测试会创建任务、运行用户程序并回收任务。
    pub fn oslab_judge_lab_5_testcase();

    /// 先运行正确的 C、Rust 程序，接着试各种不符合要求的 ELF。
    pub fn oslab_judge_lab_5_group_loader_testcase();
    /// ELF-LOAD-01 · elf.load-c　运行 C 程序，再试写代码、写只读数据和从数据页取指。
    pub fn oslab_judge_lab_5_case_elf_load_c_testcase();
    /// ELF-LOAD-02 · elf.load-rust　在 Rust 程序入口检查初始栈和参数，再试读保护页和从栈取指。
    pub fn oslab_judge_lab_5_case_elf_load_rust_testcase();
    /// ELF-LOAD-03 · elf.sectionless　删除节表信息后，仍能按程序头装入并运行同一个 C 程序。
    pub fn oslab_judge_lab_5_case_elf_sectionless_testcase();
    /// ELF-LOAD-04 · elf.section-poisoned　只改坏节表位置，装入和运行不应受影响。
    pub fn oslab_judge_lab_5_case_elf_section_poisoned_testcase();
    /// ELF-LOAD-05 · elf.reject.truncated-header　文件头没写完，应在读取头字段前拒绝。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_header_testcase();
    /// ELF-LOAD-06 · elf.reject.truncated-phdr　即使第一项能读，也要检查表中最后一项是否在文件里。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_phdr_testcase();
    /// ELF-LOAD-07 · elf.reject.truncated-segment　拒绝缺少文件字节的装载段，不能拿零填充代替。
    pub fn oslab_judge_lab_5_case_elf_reject_truncated_segment_testcase();
    /// ELF-LOAD-08 · elf.reject.range-overflow　计算虚拟地址加内存长度时发生溢出，应拒绝装入。
    pub fn oslab_judge_lab_5_case_elf_reject_range_overflow_testcase();
    /// ELF-LOAD-09 · elf.reject.overlapping-loads　段边界按页取整后重叠，应拒绝装入。
    pub fn oslab_judge_lab_5_case_elf_reject_overlapping_loads_testcase();
    /// ELF-LOAD-10 · elf.reject.entry-nonexec　入口地址可以读，但不能取指，应拒绝装入。
    pub fn oslab_judge_lab_5_case_elf_reject_entry_nonexec_testcase();
    /// ELF-LOAD-11 · elf.reject.wrong-machine　文件头指定 x86-64，应拒绝装入。
    pub fn oslab_judge_lab_5_case_elf_reject_wrong_machine_testcase();
    /// ELF-LOAD-12 · elf.reject.unsupported-interp　拒绝含 PT_INTERP 的文件。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_interp_testcase();
    /// ELF-LOAD-13 · elf.reject.unsupported-dynamic　拒绝含 PT_DYNAMIC 的文件。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_dynamic_testcase();
    /// ELF-LOAD-14 · elf.reject.unsupported-tls　拒绝含 PT_TLS 的文件。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_tls_testcase();
    /// ELF-LOAD-15 · elf.reject.unsupported-unknown　遇到不在允许集合内的程序头类型，拒绝装入。
    pub fn oslab_judge_lab_5_case_elf_reject_unsupported_unknown_testcase();

    /// 在装入失败、连续运行和重用代码页之后核对资源与指令。
    pub fn oslab_judge_lab_5_group_recovery_testcase();
    /// ELF-RECOVERY-01 · elf.oom-rollback　装载失败后任务号清零、原文件不变、页数恢复。归还物理页，用同一文件重试。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_testcase();
    /// ELF-RECOVERY-01 · C　只剩一页或零页时装入 ELF。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_C_testcase();
    /// ELF-RECOVERY-01 · Rust　只剩一页或零页时装入 ELF。
    pub fn oslab_judge_lab_5_case_elf_oom_rollback_Rust_testcase();
    /// ELF-RECOVERY-02 · elf.load-repeat　把同一个 C 程序装入三次，核对三个任务号和回收后的页数。
    pub fn oslab_judge_lab_5_case_elf_load_repeat_testcase();
    /// ELF-RECOVERY-03 · elf.physical-reuse　A 退出后从页池再次取到它的入口物理页，归还后清点剩余页数。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_testcase();
    /// ELF-RECOVERY-03 · C　回收 A 的代码页。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_C_testcase();
    /// ELF-RECOVERY-03 · Rust　回收 A 的代码页。
    pub fn oslab_judge_lab_5_case_elf_physical_reuse_Rust_testcase();
    /// ELF-RECOVERY-04 · elf.new-code-visible　把 B 的代码放到 A 用过的物理页，A 以 33 退出，B 应以 66 退出。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_testcase();
    /// ELF-RECOVERY-04 · C　同一页上的新指令。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_C_testcase();
    /// ELF-RECOVERY-04 · Rust　同一页上的新指令。
    pub fn oslab_judge_lab_5_case_elf_new_code_visible_Rust_testcase();
}

// 实验六　用户堆与 brk
unsafe extern "C" {
    /// 为每个空间单独记录用户堆的下界和当前末尾。运行前先接好 ELF 装入和 brk。
    pub fn oslab_judge_lab_6_testcase();

    /// 把用户堆放大再缩小，让另一个任务继续使用自己的堆。也要试试内存不足时的返回值。
    pub fn oslab_judge_lab_6_group_brk_testcase();
    /// BRK-01 · brk.byte-page　让堆尾跨过一页，缩回页内，再次增长时检查新页是否清零。
    pub fn oslab_judge_lab_6_case_brk_byte_page_testcase();
    /// BRK-02 · brk.bounds　映射冲突时堆尾不变。撤销冲突后能长到保护页起点，超过一个字节也要拒绝。
    pub fn oslab_judge_lab_6_case_brk_bounds_testcase();
    /// BRK-03 · brk.oom-rollback　暂停任务，只留一张空闲页。再次增长失败后核对堆尾、旧数据和剩余页数。
    pub fn oslab_judge_lab_6_case_brk_oom_rollback_testcase();
    /// BRK-04 · brk.user-buffer　缩堆前能输出 ABCD，缩堆后同一范围应返回 -14，一个字节也不输出。
    pub fn oslab_judge_lab_6_case_brk_user_buffer_testcase();
    /// BRK-05 · brk.exit-hygiene　回收写满 0xa5 的堆页，下一任务拿到这页时应读到全零。
    pub fn oslab_judge_lab_6_case_brk_exit_hygiene_testcase();
}

// 实验七　轮转、抢占和等待
unsafe extern "C" {
    /// 先完成时钟抢占、睡眠和键盘等待。调度器要能在没有就绪任务时等到下一次唤醒。
    pub fn oslab_judge_lab_7_testcase();

    /// 用两种语言编写的任务检查抢占、让出、睡眠和输入等待。
    pub fn oslab_judge_lab_7_group_scheduler_testcase();
    /// SCHED-01 · sched.preempt　两个任务只计算，不主动让出。先运行的任务尚未结束，另一方也能开始计数。
    pub fn oslab_judge_lab_7_case_sched_preempt_testcase();
    /// SCHED-01 · C　两个计算任务都能被抢占。
    pub fn oslab_judge_lab_7_case_sched_preempt_C_testcase();
    /// SCHED-01 · Rust　两个计算任务都能被抢占。
    pub fn oslab_judge_lab_7_case_sched_preempt_Rust_testcase();
    /// SCHED-02 · sched.rr　记下两个任务的计数，核对两边的值都能再往前走。
    pub fn oslab_judge_lab_7_case_sched_rr_testcase();
    /// SCHED-02 · C　两个计数都能继续增长。
    pub fn oslab_judge_lab_7_case_sched_rr_C_testcase();
    /// SCHED-02 · Rust　两个计数都能继续增长。
    pub fn oslab_judge_lab_7_case_sched_rr_Rust_testcase();
    /// SCHED-03 · sched.sleep　A 记录起始时间再睡眠，B 在 A 睡着时继续计算。
    pub fn oslab_judge_lab_7_case_sched_sleep_testcase();
    /// SCHED-03 · C　A 睡眠时 B 开始计算。
    pub fn oslab_judge_lab_7_case_sched_sleep_C_testcase();
    /// SCHED-03 · Rust　A 睡眠时 B 开始计算。
    pub fn oslab_judge_lab_7_case_sched_sleep_Rust_testcase();
    /// SCHED-04 · sched.idle　只留下一个睡眠任务，等满 200 毫秒才能醒来。
    pub fn oslab_judge_lab_7_case_sched_idle_testcase();
    /// SCHED-04 · C　最后一个睡眠任务到期。
    pub fn oslab_judge_lab_7_case_sched_idle_C_testcase();
    /// SCHED-04 · Rust　最后一个睡眠任务到期。
    pub fn oslab_judge_lab_7_case_sched_idle_Rust_testcase();
    /// SCHED-05 · sched.input-wait　A 等输入时先等到 B 退出，再送入 q。A 的四字节读取只返回一个字节。
    pub fn oslab_judge_lab_7_case_sched_input_wait_testcase();
    /// SCHED-05 · C　先等 B 退出，再给 A 一个 q。
    pub fn oslab_judge_lab_7_case_sched_input_wait_C_testcase();
    /// SCHED-05 · Rust　先等 B 退出，再给 A 一个 q。
    pub fn oslab_judge_lab_7_case_sched_input_wait_Rust_testcase();
    /// SCHED-06 · sched.isolation　A、B 的计数放在同一虚拟地址，查表时应找到两张不同的物理页。
    pub fn oslab_judge_lab_7_case_sched_isolation_testcase();
    /// SCHED-06 · C　相同地址里的两份计数。
    pub fn oslab_judge_lab_7_case_sched_isolation_C_testcase();
    /// SCHED-06 · Rust　相同地址里的两份计数。
    pub fn oslab_judge_lab_7_case_sched_isolation_Rust_testcase();
    /// SCHED-07 · sched.reclaim　改写原参数缓冲区，两任务仍拿到各自的四个参数。退出值低八位都是 23，回收后用旧任务号再查应得 -2。
    pub fn oslab_judge_lab_7_case_sched_reclaim_testcase();
    /// SCHED-07 · C　启动参数、退出值和回收后的任务号。
    pub fn oslab_judge_lab_7_case_sched_reclaim_C_testcase();
    /// SCHED-07 · Rust　启动参数、退出值和回收后的任务号。
    pub fn oslab_judge_lab_7_case_sched_reclaim_Rust_testcase();
}

// 实验八　消息队列
unsafe extern "C" {
    /// 先实现普通队列。涉及子任务的完成通知留到实验十。
    pub fn oslab_judge_lab_8_testcase();

    /// 收发普通消息。队列满、接收地址无效和接收者睡眠时都要保持消息顺序。
    pub fn oslab_judge_lab_8_group_message_queue_testcase();
    /// 只跑本组的 C 用户程序。
    pub fn oslab_judge_lab_8_group_message_queue_c_testcase();
    /// 只跑本组的 Rust 用户程序。
    pub fn oslab_judge_lab_8_group_message_queue_rust_testcase();
    /// MQ-01 · mq.fifo　先后接收 A、B、C 和内核的 64 字节，逐条核对来源和载荷。
    pub fn oslab_judge_lab_8_case_mq_fifo_testcase();
    /// MQ-01 · C　三个发送者和一条内核消息。
    pub fn oslab_judge_lab_8_case_mq_fifo_c_testcase();
    /// MQ-01 · Rust　三个发送者和一条内核消息。
    pub fn oslab_judge_lab_8_case_mq_fifo_rust_testcase();
    /// MQ-02 · mq.capacity　第 17 次创建返回 -28。满队列发送返回 -11。取走一部分，再发消息检查顺序。
    pub fn oslab_judge_lab_8_case_mq_capacity_testcase();
    /// MQ-02 · C　用完队列槽，再让队尾绕回开头。
    pub fn oslab_judge_lab_8_case_mq_capacity_c_testcase();
    /// MQ-02 · Rust　用完队列槽，再让队尾绕回开头。
    pub fn oslab_judge_lab_8_case_mq_capacity_rust_testcase();
    /// MQ-03 · mq.competing-receivers　让两个任务先等待，再发 A 和 B。两人各收一条，谁先收到 A 都可以。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_testcase();
    /// MQ-03 · C　两个接收者竞争 A 和 B。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_c_testcase();
    /// MQ-03 · Rust　两个接收者竞争 A 和 B。
    pub fn oslab_judge_lab_8_case_mq_competing_receivers_rust_testcase();
    /// MQ-04 · mq.bad-pointer　坏地址不能改写栈顶的八个字节。换用完整的缓冲区，仍能先后读到 A 和 B。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_testcase();
    /// MQ-04 · C　接收区只有前 8 字节可写。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_c_testcase();
    /// MQ-04 · Rust　接收区只有前 8 字节可写。
    pub fn oslab_judge_lab_8_case_mq_bad_pointer_rust_testcase();
    /// MQ-05 · mq.delete-waiters　删队列后两个等待者都应得 -43。新队列里的 X 留给新读者。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_testcase();
    /// MQ-05 · C　删除空队列，立即复用同一个槽。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_c_testcase();
    /// MQ-05 · Rust　删除空队列，立即复用同一个槽。
    pub fn oslab_judge_lab_8_case_mq_delete_waiters_rust_testcase();
    /// MQ-06 · mq.owner-exit　所有者已经退出，等待者得 -43。用退出者的编号建队、发消息或删队都应得 -22。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_testcase();
    /// MQ-06 · C　退出后暂时不回收任务。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_c_testcase();
    /// MQ-06 · Rust　退出后暂时不回收任务。
    pub fn oslab_judge_lab_8_case_mq_owner_exit_rust_testcase();
}

// 实验九　MiniFS 文件系统
unsafe extern "C" {
    /// 建议在实验五之后做。先卸载自己试用的镜像，各项测试会挂载自己的 MiniFS。
    pub fn oslab_judge_lab_9_testcase();

    /// 用八个无参用户程序检查创建、读写和删除文件。
    pub fn oslab_judge_lab_9_group_minifs_testcase();
    /// FILE-01 · create-delete　创建 new，试重名、读空文件、删除和再次读取，最后重建同名文件。
    pub fn oslab_judge_lab_9_case_create_delete_testcase();
    /// FILE-02 · capacity　用完普通槽以后再创建，即使还有大槽空着也要返回 -28。
    pub fn oslab_judge_lab_9_case_capacity_testcase();
    /// FILE-03 · overwrite　把 seed 从 abc 覆盖为 xyz，再覆盖为空，三次读取的长度分别为 3、3、0。
    pub fn oslab_judge_lab_9_case_overwrite_testcase();
    /// FILE-04 · short-read　读三字节文件，先给两字节的缓冲区，应返回 -90，目的区不变。
    pub fn oslab_judge_lab_9_case_short_read_testcase();
    /// FILE-05 · bad-read-pointer　只检查实际文件长度。最后一个字节写不到时，整个目的区都应保持原样。
    pub fn oslab_judge_lab_9_case_bad_read_pointer_testcase();
    /// FILE-06 · bad-write-pointer　第三个源字节读不到，写入失败后仍能读回 abc。
    pub fn oslab_judge_lab_9_case_bad_write_pointer_testcase();
    /// FILE-07 · oversized-write　同时超过槽容量和使用无效地址，先报 -27，原内容保持不变。
    pub fn oslab_judge_lab_9_case_oversized_write_testcase();
    /// FILE-08 · bad-names　试空名、斜杠、49 字节名称，再区分前 47 字节相同的两个文件。
    pub fn oslab_judge_lab_9_case_bad_names_testcase();
    /// 只调用挂载、查找和卸载。先换到合法镜像，再逐一尝试 25 张损坏的镜像。
    pub fn oslab_judge_lab_9_group_mount_testcase();
    /// MINIFS-ROOT-01 · replace-root　不卸载就挂上从奇数地址开始的新镜像。槽大小不同，seed 从 abc 换成 xyz。卸载后应查不到 seed。
    pub fn oslab_judge_lab_9_case_replace_root_testcase();
    /// MINIFS-IMAGE-01 · bad-magic　改掉偏移 0 的第一个字节，拒绝这张镜像。
    pub fn oslab_judge_lab_9_case_bad_magic_testcase();
    /// MINIFS-IMAGE-02 · bad-version　版本改为 3，应保留原先挂载的镜像。
    pub fn oslab_judge_lab_9_case_bad_version_testcase();
    /// MINIFS-IMAGE-03 · bad-header-size　偏移 10 处的头长度不再是 64 字节，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_header_size_testcase();
    /// MINIFS-IMAGE-04 · bad-entry-size　偏移 12 处的目录项长度不再是 64 字节，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_entry_size_testcase();
    /// MINIFS-IMAGE-05 · bad-name-width　名字字段的宽度不再是 48 字节，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_name_width_testcase();
    /// MINIFS-IMAGE-06 · bad-entry-count　目录项数改为 0，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_entry_count_testcase();
    /// MINIFS-IMAGE-07 · bad-slot-size　普通槽容量改为 4097 字节，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_slot_size_testcase();
    /// MINIFS-IMAGE-08 · bad-table-offset　目录表没有紧跟镜像头，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_table_offset_testcase();
    /// MINIFS-IMAGE-09 · bad-data-offset　数据区起点与对齐后的目录表末端不符，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_data_offset_testcase();
    /// MINIFS-IMAGE-10 · bad-image-size　声明的总长度与实际字节数不符，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_image_size_testcase();
    /// MINIFS-IMAGE-11 · bad-flags　偏移 48 处出现未定义的标志，挂载应失败。
    pub fn oslab_judge_lab_9_case_bad_flags_testcase();
    /// MINIFS-IMAGE-12 · header-reserved　第一处保留字段的首字节改成 1，挂载应失败。
    pub fn oslab_judge_lab_9_case_header_reserved_testcase();
    /// MINIFS-IMAGE-13 · header-reserved1　第二处保留字段的首字节改成 1，挂载应失败。
    pub fn oslab_judge_lab_9_case_header_reserved1_testcase();
    /// MINIFS-IMAGE-14 · entry-state　只允许空闲和已用两种状态。将状态改为 2，挂载应失败。
    pub fn oslab_judge_lab_9_case_entry_state_testcase();
    /// MINIFS-IMAGE-15 · entry-name-length　已占用目录项的名字长度为零，挂载应失败。
    pub fn oslab_judge_lab_9_case_entry_name_length_testcase();
    /// MINIFS-IMAGE-16 · entry-reserved　目录项的保留字节改为 1，挂载应失败。
    pub fn oslab_judge_lab_9_case_entry_reserved_testcase();
    /// MINIFS-IMAGE-17 · file-too-large　文件长度比所在槽的容量大 1，挂载应失败。
    pub fn oslab_judge_lab_9_case_file_too_large_testcase();
    /// MINIFS-IMAGE-18 · invalid-name-byte　文件名的第一个字节改成斜杠，挂载应失败。
    pub fn oslab_judge_lab_9_case_invalid_name_byte_testcase();
    /// MINIFS-IMAGE-19 · name-tail　名字 seed 后面还有非零字节，挂载应失败。
    pub fn oslab_judge_lab_9_case_name_tail_testcase();
    /// MINIFS-IMAGE-20 · entry-reserved1　修改偏移 120 处的字节，使槽起点不再按页对齐，挂载应失败。
    pub fn oslab_judge_lab_9_case_entry_reserved1_testcase();
    /// MINIFS-IMAGE-21 · free-entry-nonzero　空闲目录项的前 56 字节没有清零，挂载应失败。
    pub fn oslab_judge_lab_9_case_free_entry_nonzero_testcase();
    /// MINIFS-IMAGE-22 · alignment-padding　目录和数据区之间的第一个填充字节改成 1，挂载应失败。
    pub fn oslab_judge_lab_9_case_alignment_padding_testcase();
    /// MINIFS-IMAGE-23 · duplicate-name　保留两个不同的数据槽，把第二个文件改成与第一个同名，挂载应失败。
    pub fn oslab_judge_lab_9_case_duplicate_name_testcase();
    /// MINIFS-IMAGE-24 · truncated-image　截去镜像最后一个字节，最后一个槽不再完整，挂载应失败。
    pub fn oslab_judge_lab_9_case_truncated_image_testcase();
    /// MINIFS-IMAGE-25 · trailing-image　在最后一个槽后补一个零，挂载仍应失败。
    pub fn oslab_judge_lab_9_case_trailing_image_testcase();

    /// 运行 Rust 文件程序，写入、读取、清空并删除同一个文件。
    pub fn oslab_judge_lab_9_group_minifs_interop_testcase();
    /// FILE-09 · Rust-wrapper-roundtrip　写入四字节的 RUST，读回后把文件清空，再删除并确认找不到它。
    pub fn oslab_judge_lab_9_case_Rust_wrapper_roundtrip_testcase();
}

// 实验十　从 shell 启动前台程序
unsafe extern "C" {
    /// 需要参数栈、spawn 和子任务完成通知。先运行测试，等它返回后再挂载课程盘启动 shell。
    pub fn oslab_judge_lab_10_testcase();

    /// 检查参数个数、编码和地址。参数传错以后，父任务还要能再次启动程序。
    pub fn oslab_judge_lab_10_group_app_abi_testcase();
    /// APP-ABI-02 · app-abi.argv-completion　依次试参数个数、格式、UTF-8 和地址错误。改用合法参数，原队列仍能等到子任务退出。
    pub fn oslab_judge_lab_10_case_app_abi_argv_completion_testcase();
    /// APP-ABI-03 · app-abi.foreground-byte　读错描述符得 -9。从标准输入读一个 X 再输出，末尾不能多出换行。
    pub fn oslab_judge_lab_10_case_app_abi_foreground_byte_testcase();

    /// 把参数复制到子任务的新栈上，再从父任务检查退出结果。
    pub fn oslab_judge_lab_10_group_spawn_testcase();
    /// SPAWN-01 · spawn.multi-argv　启动程序时保留空串和空格，检查第 32 项及第 4096 个字节。
    pub fn oslab_judge_lab_10_case_spawn_multi_argv_testcase();
    /// SPAWN-02 · spawn.queue-owner　子任务借用父任务的另一条队列启动程序，应得 -1。两条队列之后仍能收发消息。
    pub fn oslab_judge_lab_10_case_spawn_queue_owner_testcase();
    /// SPAWN-03 · spawn.queue-empty　队列里还留着 n，启动应返回 -16，并保留这条消息。
    pub fn oslab_judge_lab_10_case_spawn_queue_empty_testcase();
    /// SPAWN-04 · spawn.queue-unbound　第一次启动的关联还在。用原队列和备用队列再次启动，都应得 -16。
    pub fn oslab_judge_lab_10_case_spawn_queue_unbound_testcase();
    /// SPAWN-05 · spawn.reserved-send　完成队列还在等通知，普通发送应返回 -16，不能占用通知的位置。
    pub fn oslab_judge_lab_10_case_spawn_reserved_send_testcase();
    /// SPAWN-06 · spawn.repeated-foreground　依次等到两个不同的子任务退出，再收发 n，不能多出一条旧通知。
    pub fn oslab_judge_lab_10_case_spawn_repeated_foreground_testcase();

    /// 用普通队列接收完成通知。试一次接收失败，再试提前删除队列。
    pub fn oslab_judge_lab_10_group_completion_testcase();
    /// 只跑本组的 C 用户程序。
    pub fn oslab_judge_lab_10_group_completion_c_testcase();
    /// 只跑本组的 Rust 用户程序。
    pub fn oslab_judge_lab_10_group_completion_rust_testcase();
    /// MQ-07 · mq.completion-reservation　先用坏地址接收，再读出已回收子任务的唯一一条通知，状态为 23。领完才能发送普通消息。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_testcase();
    /// MQ-07 · C　回收子任务后再领取通知。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_c_testcase();
    /// MQ-07 · Rust　回收子任务后再领取通知。
    pub fn oslab_judge_lab_10_case_mq_completion_reservation_rust_testcase();
    /// MQ-08 · mq.completion-cancel　子任务运行时删掉完成队列。重建后仍能装下 16 条普通消息，没有混进旧通知。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_testcase();
    /// MQ-08 · C　父任务删除队列，子任务继续执行。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_c_testcase();
    /// MQ-08 · Rust　父任务删除队列，子任务继续执行。
    pub fn oslab_judge_lab_10_case_mq_completion_cancel_rust_testcase();
}

// 实验十一　运行应用、出错恢复和资源回收
unsafe extern "C" {
    /// 先让 shell 能退出并回收前台任务。随后会在同一次开机中反复启动应用。
    pub fn oslab_judge_lab_11_testcase();

    /// 让 C 任务计数、Rust 任务定时输出，检查抢占和同址隔离。
    pub fn oslab_judge_lab_11_group_concurrency_testcase();
    /// CONCURRENT-01 · scheduler.concurrent-isolation　C 一直计数，Rust 在两次睡眠之间输出。两边都要有进展，写入同一虚拟地址互不影响。
    pub fn oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase();

    /// 交错执行创建、退出、删除队列和接收通知，检查回收时机。
    pub fn oslab_judge_lab_11_group_lifecycle_testcase();
    /// LIFECYCLE-01 · lifecycle.repeated-spawn　第八个子任务先退出再接收。九个任务号各不相同，每次恰好收到一条通知。
    pub fn oslab_judge_lab_11_case_lifecycle_repeated_spawn_testcase();
    /// LIFECYCLE-02 · lifecycle.early-exit　先后改变正常退出和异常终止的顺序，分别核对通知里的任务号、状态和原因。
    pub fn oslab_judge_lab_11_case_lifecycle_early_exit_testcase();
    /// LIFECYCLE-03 · lifecycle.delete-cancel　原读取返回 -9，父任务读到 x，子任务仍能继续到退出。
    pub fn oslab_judge_lab_11_case_lifecycle_delete_cancel_testcase();
    /// LIFECYCLE-04 · lifecycle.owner-exit　父任务退出后，子任务仍能等到 k。新建的队列不收到旧通知。
    pub fn oslab_judge_lab_11_case_lifecycle_owner_exit_testcase();
    /// LIFECYCLE-05 · lifecycle.resource-baseline　反复启动、删队列和所有者退出后，比较可分配的页、任务和队列数量。
    pub fn oslab_judge_lab_11_case_lifecycle_resource_baseline_testcase();

    /// 通过 shell 在编辑器里改文件，再用 cat 读回来。
    pub fn oslab_judge_lab_11_group_shell_file_testcase();
    /// SHELL-FILE-01 · shell.file-roundtrip　在同一内核上检查三次编辑会话，核对终端重绘和 cat 读回的每个字节。
    pub fn oslab_judge_lab_11_case_shell_file_roundtrip_testcase();

    /// 输入不存在的命令，或让装入和运行失败，观察 shell 还能否继续接收命令。
    pub fn oslab_judge_lab_11_group_shell_recovery_testcase();
    /// SHELL-RECOVERY-01 · shell.recovery.missing-file　输入 missing，启动返回 -2，shell 接着读命令。
    pub fn oslab_judge_lab_11_case_shell_recovery_missing_file_testcase();
    /// SHELL-RECOVERY-02 · shell.recovery.bad-elf　输入 badelf，装载返回 -8，不能创建子任务。下一次提示符仍应出现。
    pub fn oslab_judge_lab_11_case_shell_recovery_bad_elf_testcase();
    /// SHELL-RECOVERY-03 · shell.recovery.memory-exhaustion　取走所有普通页后启动返回 -12。归还页后能用原来的完成队列再次启动。
    pub fn oslab_judge_lab_11_case_shell_recovery_memory_exhaustion_testcase();
    /// SHELL-RECOVERY-04 · shell.recovery.task-trap　等到状态 -1、原因 2 的通知，shell 重新取得输入。
    pub fn oslab_judge_lab_11_case_shell_recovery_task_trap_testcase();

    /// 让同一个 shell 连续启动程序，再检查任务号、队列和可用页数。
    pub fn oslab_judge_lab_11_group_soak_testcase();
    /// SOAK-01 · soak.exhaustion-rollback-and-recovery　创建失败不留下通知。归还页后应能完成八轮，收齐 2048 条记录。
    pub fn oslab_judge_lab_11_case_soak_exhaustion_rollback_and_recovery_testcase();
    /// SOAK-02 · soak.repeated-c　每轮启动 256 个子任务。核对四轮的退出值、通知数和 1024 个不同的任务号。
    pub fn oslab_judge_lab_11_case_soak_repeated_c_testcase();
    /// SOAK-03 · soak.repeated-rust　用 Rust 连跑四轮，核对完成通知、任务号和队列删除，四个父任务都以 0 退出。
    pub fn oslab_judge_lab_11_case_soak_repeated_rust_testcase();
    /// SOAK-04 · soak.missing-entry-recovery　找不到程序时没有子任务。cat 找不到文件时已有子任务，并以 1 退出。
    pub fn oslab_judge_lab_11_case_soak_missing_entry_recovery_testcase();
    /// SOAK-05 · soak.same-run-resource-baseline　保持同一个 shell 和队列，比较 2048 次启动前后的资源数。最后回收 shell，再核对所有普通页。
    pub fn oslab_judge_lab_11_case_soak_same_run_resource_baseline_testcase();
}

// 实验十二　图形、按键与 mGBA
unsafe extern "C" {
    /// 选做。准备好 DMA、显示、按键和前台应用，给测试留下空闲的 GPU。
    pub fn oslab_judge_lab_12_testcase();

    /// 申请、固定、解除固定和释放缓冲区。检查设备能看到的字节范围。
    pub fn oslab_judge_lab_12_group_dma_testcase();
    /// DMA-01 · graphics.dma.alignment-translation-oom　申请 4097 字节，查询跨页地址，耗尽后重试。归还再申请，旧租约不能继续用。
    pub fn oslab_judge_lab_12_case_graphics_dma_alignment_translation_oom_testcase();
    /// DMA-02 · graphics.dma.device-completion-reuse　显示蓝帧期间不能归还设备还在访问的页。再试页耗尽时提交图像，归还页后重试。
    pub fn oslab_judge_lab_12_case_graphics_dma_device_completion_reuse_testcase();

    /// 试无效帧、很窄的画面和边界像素，观察哪一帧留在屏幕上。
    pub fn oslab_judge_lab_12_group_frame_boundaries_testcase();
    /// FRAME-05 · graphics.frame.invalid-format　宽、高和长度不变，仅将 BGRA8888 改成不支持的格式 2，应报参数错误。
    pub fn oslab_judge_lab_12_case_graphics_frame_invalid_format_testcase();
    /// FRAME-06 · graphics.frame.short-length　64 行 64 列只给 16383 字节，不能自行补齐。
    pub fn oslab_judge_lab_12_case_graphics_frame_short_length_testcase();
    /// FRAME-07 · graphics.frame.long-length　64 行 64 列给 16385 字节，应先拒绝错误长度，不读多余的字节。
    pub fn oslab_judge_lab_12_case_graphics_frame_long_length_testcase();
    /// FRAME-08 · graphics.frame.zero-width　提交宽 0、高 1 的图像，应报参数错误，不能当作清屏。
    pub fn oslab_judge_lab_12_case_graphics_frame_zero_width_testcase();
    /// FRAME-09 · graphics.frame.zero-height　提交宽 1、高 0 的图像，即使字节数也为零，仍应报参数错误。
    pub fn oslab_judge_lab_12_case_graphics_frame_zero_height_testcase();
    /// FRAME-10 · graphics.frame.width-over-max　长度符合宽高，宽度却比上限 1280 多一列，应报参数错误。
    pub fn oslab_judge_lab_12_case_graphics_frame_width_over_max_testcase();
    /// FRAME-11 · graphics.frame.height-over-max　长度符合宽高，高度却比上限 720 多一行，应报参数错误。
    pub fn oslab_judge_lab_12_case_graphics_frame_height_over_max_testcase();
    /// FRAME-12 · graphics.frame.unmapped-range　先显示蓝帧，再试整帧越界、最后一个像素越界和地址溢出。原画面不变。
    pub fn oslab_judge_lab_12_case_graphics_frame_unmapped_range_testcase();

    /// 让用户程序画图、读取按键并检查输入溢出。
    pub fn oslab_judge_lab_12_group_graphics_workloads_testcase();
    /// FRAME-01 · graphics.frame.solid-copy　提交成功立刻把数组涂红，屏幕的 4096 个像素仍应全蓝。
    pub fn oslab_judge_lab_12_case_graphics_frame_solid_copy_testcase();
    /// FRAME-02 · graphics.frame.checkerboard　左上角是黑色，每隔八个像素换色。逐个检查位置和颜色。
    pub fn oslab_judge_lab_12_case_graphics_frame_checkerboard_testcase();
    /// FRAME-03 · graphics.frame.minimum　先显示一个紫色像素，再看驱动怎样用最后一列和最后一行补足 16 个像素。
    pub fn oslab_judge_lab_12_case_graphics_frame_minimum_testcase();
    /// FRAME-04 · graphics.frame.maximum-border　上下两边红蓝，左右两边绿白。角点按上下边取色，并检查内部全部像素。
    pub fn oslab_judge_lab_12_case_graphics_frame_maximum_border_testcase();
    /// INPUT-01 · graphics.input.empty　空读应立即返回。反复读取时，同伴仍能做完 32 次睡眠。
    pub fn oslab_judge_lab_12_case_graphics_input_empty_testcase();
    /// INPUT-02 · graphics.input.keyboard-a-press-release　写入失败保留按键。请求一条不拆组，换足够大的缓冲区能读到按下和松开。
    pub fn oslab_judge_lab_12_case_graphics_input_keyboard_a_press_release_testcase();
    /// INPUT-03 · graphics.input.overflow-recover　满队列再来一组，先读到丢弃 66 条的标记，随后仍能收取三组更新。
    pub fn oslab_judge_lab_12_case_graphics_input_overflow_recover_testcase();

    /// 用测试 ROM 运行 50 帧，核对画面并检查退出后归还的资源。
    pub fn oslab_judge_lab_12_group_mgba_testcase();
    /// MGBA-01 · graphics.mgba.rom-load-display-input　运行测试 ROM，确认第 16、32、48 帧依次为蓝、红、蓝。第 50 帧结束后检查回收。
    pub fn oslab_judge_lab_12_case_graphics_mgba_rom_load_display_input_testcase();
}
