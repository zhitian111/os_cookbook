//! 早期借用映射只需页表格式与权限位；页面尚不由内核分配。
use core::arch::asm;
/// 用户地址区间从 64 KiB 处开始，低端保留以捕获空指针附近的访问。
pub const USER_START: usize = 0x10000;
/// 课程固定用户地址上界，等于用户栈顶，按开区间处理。
pub const USER_END: usize = 0x3fff_ff0000;
/// 取虚址的指定 VPN 分量，跳过 12 位页内偏移，每级索引宽 9 位。
///
/// # 参数
///
/// - `va`：要翻译、建立或撤销映射的虚拟地址。
/// - `level`：Sv39 遍历层号，2 为根层，0 为 4 KiB 叶所在层。
pub fn vpn(va: usize, level: usize) -> usize {
    (va >> (12 + level * 9)) & 511
}
/// 从 PTE 第 10 位起取物理页号，再补回 12 个零得到页首地址。
///
/// # 参数
///
/// - `pte`：含物理页号和标志的 Sv39 页表项。
pub fn table_physical(pte: usize) -> usize {
    (pte >> 10) << 12
}
/// 把物理页号移到 PTE 的 PPN 字段并设置有效位。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
pub fn pointer(pa: usize) -> usize {
    (pa >> 12 << 10) | 1
}
/// 只携带硬件叶的读写执行位，构造时校验权限组合。
#[derive(Clone, Copy)]
pub struct Permissions(u8);
impl Permissions {
    /// 把课程 R/W/X/U 标志翻译到硬件位位序，拒绝保留位和无读权限的写入。
    ///
    /// # 参数
    ///
    /// - `bits`：公开权限位组合，按 R、W、X、U 次序编码。
    pub fn from_semantic(bits: u64) -> Option<Self> {
        // 公开 flags 仅接受低四位，U（8）必须置位，R/W/X（7）至少一位；可写叶还须可读。
        (bits & !15 == 0 && bits & 8 != 0 && bits & 7 != 0 && (bits & 2 == 0 || bits & 1 != 0))
            // R/W/X 在公开 ABI 占位 0、1、2，在 PTE 占位 1、2、3，因此整体左移一位。
            .then_some(Self(((bits & 7) << 1) as u8))
    }
    /// 取出可直接合成 PTE 的 R/W/X 位。
    pub fn bits(self) -> u8 {
        self.0
    }
}
/// 将完整 satp 切换为 next，根或模式实际改变时刷新地址翻译。
///
/// # 参数
///
/// - `next`：下一次应写入 satp 的完整模式和物理根页号。
///
/// # Safety
/// 新根必须保留当前代码、栈和后续执行所需的内核映射。
pub unsafe fn activate_satp(next: usize) {
    // 从 CSR 读当前的完整 satp 值用于比较。
    let old: usize;
    unsafe { asm!("csrr {}, satp", out(reg) old, options(nostack)) };
    // 只有新根与当前值不同时才刷新，避免无意义的全局失效。
    if old != next {
        unsafe { asm!("csrw satp, {}", "sfence.vma zero, zero", in(reg) next, options(nostack)) };
    }
}
