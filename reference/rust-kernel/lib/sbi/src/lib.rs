#![no_std]
#![deny(unsafe_op_in_unsafe_fn)]

//! 已提供的 RV64 SBI 固件调用：BASE 查询、TIME 定时器、SRST 重启/关机。
//! 内核在 S 态用 ecall 请求 OpenSBI 服务；这不是用户态系统调用分派器。
//! SBI error 保留固件错误域，即使数值相同也不能当作用户 ABI 的 errno。


/// 固件调用的 RV64 寄存器绑定与 I/O 屏障。
mod arch;

// 扩展 ID 放入 a7，扩展中的函数 ID 放入 a6。
/// SBI 规范将 0x10 分给基础扩展，a7 放此值，a6 再选择具体查询。
pub const SBI_EID_BASE: usize = 0x10;
/// SBI 扩展编号由 ASCII 的 TIME 四字节组成，用于设置绝对计时期限。
pub const SBI_EID_TIME: usize = 0x5449_4d45;
/// SBI 扩展编号由 ASCII 的 SRST 四字节组成，用于请求系统复位。
pub const SBI_EID_SRST: usize = 0x5352_5354;

/// SBI 在 a0 返回 0 表示成功，随后可按所调用的功能解释 a1。
pub const SBI_SUCCESS: isize = 0;
/// SBI 规范在返回寄存器 a0 中用此负数表示“通用失败”。
pub const SBI_ERR_FAILED: isize = -1;
/// SBI 规范在返回寄存器 a0 中用此负数表示“不支持所请求功能”。
pub const SBI_ERR_NOT_SUPPORTED: isize = -2;
/// SBI 规范在返回寄存器 a0 中用此负数表示“参数无效”。
pub const SBI_ERR_INVALID_PARAM: isize = -3;
/// SBI 规范在返回寄存器 a0 中用此负数表示“固件拒绝请求”。
pub const SBI_ERR_DENIED: isize = -4;
/// SBI 规范在返回寄存器 a0 中用此负数表示“传入的地址无效”。
pub const SBI_ERR_INVALID_ADDRESS: isize = -5;
/// SBI 规范在返回寄存器 a0 中用此负数表示“资源已可用”。
pub const SBI_ERR_ALREADY_AVAILABLE: isize = -6;
/// SBI 规范在返回寄存器 a0 中用此负数表示“目标已启动”。
pub const SBI_ERR_ALREADY_STARTED: isize = -7;
/// SBI 规范在返回寄存器 a0 中用此负数表示“目标已停止”。
pub const SBI_ERR_ALREADY_STOPPED: isize = -8;
/// SBI 规范在返回寄存器 a0 中用此负数表示“共享内存不可用”。
pub const SBI_ERR_NO_SHMEM: isize = -9;
/// SBI 规范在返回寄存器 a0 中用此负数表示“当前状态不允许该操作”。
pub const SBI_ERR_INVALID_STATE: isize = -10;
/// SBI 规范在返回寄存器 a0 中用此负数表示“请求范围无效”。
pub const SBI_ERR_BAD_RANGE: isize = -11;
/// SBI 规范在返回寄存器 a0 中用此负数表示“操作超时”。
pub const SBI_ERR_TIMEOUT: isize = -12;
/// SBI 规范在返回寄存器 a0 中用此负数表示“输入输出失败”。
pub const SBI_ERR_IO: isize = -13;
/// SBI 规范在返回寄存器 a0 中用此负数表示“资源锁定导致请求被拒绝”。
pub const SBI_ERR_DENIED_LOCKED: isize = -14;

/// SBI BASE 的功能号，由固件接口为“查询固件支持的SBI规范版本”分配，调用时放入 a6。
const BASE_GET_SPEC_VERSION: usize = 0;
/// SBI BASE 的功能号，由固件接口为“查询SBI固件实现标识”分配，调用时放入 a6。
const BASE_GET_IMPL_ID: usize = 1;
/// SBI BASE 的功能号，由固件接口为“查询该固件实现自己的版本”分配，调用时放入 a6。
const BASE_GET_IMPL_VERSION: usize = 2;
/// SBI BASE 的功能号，由固件接口为“探测目标扩展是否可用”分配，调用时放入 a6。
const BASE_PROBE_EXTENSION: usize = 3;
/// SBI BASE 的功能号，由固件接口为“查询处理器厂商编号”分配，调用时放入 a6。
const BASE_GET_MVENDORID: usize = 4;
/// SBI BASE 的功能号，由固件接口为“查询处理器架构编号”分配，调用时放入 a6。
const BASE_GET_MARCHID: usize = 5;
/// SBI BASE 的功能号，由固件接口为“查询处理器实现编号”分配，调用时放入 a6。
const BASE_GET_MIMPID: usize = 6;
/// SBI TIME 扩展的功能 0，用来设置下一次绝对计时期限。
const TIME_SET_TIMER: usize = 0;
/// SBI SRST 扩展的功能 0，用来请求系统关机或复位。
const SRST_SYSTEM_RESET: usize = 0;
/// 与 C 兼容的 SBI 返回结构。先检查 error==SBI_SUCCESS，再读取 value。
/// 多数失败情况下 a1 未定义，所以本适配器在失败时将 value 置零。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(C)]
pub struct SbiRet {
    /// 固件返回的状态码，0 表示成功，负数表示 SBI 错误。
    pub error: isize,
    /// 成功时的扩展结果；无结果的 TIME/SRST 调用固定为零。
    pub value: usize,
}

#[derive(Clone, Copy)]
/// ecall 刚返回时 a0 和 a1 的原始值，适配层会按功能决定是否公开 value。
pub(crate) struct RawResult {
    /// a0 在返回路径按有符号机器字解释，0 为成功。
    pub(crate) error: isize,
    /// a1 在成功时由所选功能解释，错误时没有可靠的查询值。
    pub(crate) value: usize,
}

/// 归一化 BASE 查询的返回值；固件报错时将未定义的 a1 屏蔽为零。
fn word_result(raw: RawResult) -> SbiRet {
    SbiRet {
        error: raw.error,
        // 只有成功结果可以解释为查询值；其余状态保留 error 供调用者诊断。
        value: if raw.error == SBI_SUCCESS {
            raw.value
        } else {
            0
        },
    }
}

/// BASE 查询的共同入口，fid 选择查询，arg0 传第一个参数，其余参数寄存器清零。
fn base_call(fid: usize, arg0: usize) -> SbiRet {
    // 安全条件：arch::call 按 SBI 将参数绑定 a0..a7；此查询没有指针参数。
    word_result(unsafe { arch::call(arg0, 0, 0, 0, 0, 0, fid, SBI_EID_BASE) })
}

/// 查询固件实现的 SBI 规范版本。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_spec_version() -> SbiRet {
    base_call(BASE_GET_SPEC_VERSION, 0)
}

/// 查询固件实现 ID，便于识别运行环境。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_impl_id() -> SbiRet {
    base_call(BASE_GET_IMPL_ID, 0)
}

/// 查询该固件实现自己的版本号。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_impl_version() -> SbiRet {
    base_call(BASE_GET_IMPL_VERSION, 0)
}

/// 查询 eid 是否可用；error==0 且 value!=0 表示固件支持该扩展。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_probe_extension(eid: usize) -> SbiRet {
    base_call(BASE_PROBE_EXTENSION, eid)
}

/// 查询硬件厂商标识；固定平台上也可能返回零。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_mvendorid() -> SbiRet {
    base_call(BASE_GET_MVENDORID, 0)
}

/// 查询硬件架构实现标识。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_marchid() -> SbiRet {
    base_call(BASE_GET_MARCHID, 0)
}

/// 查询处理器实现版本标识。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_base_get_mimpid() -> SbiRet {
    base_call(BASE_GET_MIMPID, 0)
}

/// 设置绝对计时 tick 截止值，不是“从现在等待多少 tick”。
/// 时钟中断的使能、处理和下一次截止值安排仍由我们的内核完成。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_time_set_timer(absolute_ticks: u64) -> SbiRet {
    // 安全条件：RV64 的 a0 可完整承载 64 位 absolute_ticks。
    // raw 保存固件应答；设置定时器只有状态码需要返回。
    let raw = unsafe {
        arch::call(
            absolute_ticks as usize,
            0,
            0,
            0,
            0,
            0,
            TIME_SET_TIMER,
            SBI_EID_TIME,
        )
    };
    SbiRet {
        error: raw.error,
        value: 0,
    }
}

/// 按 reset_type/reason 请求同步关机或重启；先用 fence 排序内存与 I/O。
/// 调用者须先完成 UART 输出并等待发送排空。成功重启不返回；
/// 若固件异常地返回成功，本函数停在自旋循环；失败则返回原始 SBI 错误。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_sbi_system_reset(reset_type: u32, reason: u32) -> SbiRet {
    arch::fence_iorw();
    // 安全条件：两个参数均按 SBI 的 32 位 reset 字段传递。
    // raw 保存复位请求意外返回时的应答，以便区分固件报错与异常的成功返回。
    let raw = unsafe {
        arch::call(
            reset_type as usize,
            reason as usize,
            0,
            0,
            0,
            0,
            SRST_SYSTEM_RESET,
            SBI_EID_SRST,
        )
    };
    // 固件报告成功时系统理应已停止，持续等待能防止执行回到本应结束的内核。
    if raw.error == SBI_SUCCESS {
        loop {
            core::hint::spin_loop();
        }
    }
    SbiRet {
        error: raw.error,
        value: 0,
    }
}
