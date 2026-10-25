//! 参数先在内核中完整校验并形成连续栈帧，再一次受检复制到私有用户栈。
//! 这样没有字段写入一半才发现参数错误的路径，NULL、对齐和零填充只定义一次。
use alloc::{vec, vec::Vec};

/// 课程用户栈映射的最低虚拟地址，与栈顶相距 64 KiB。
pub const STACK_LOW: usize = 0x3fff_fe0000;
/// 课程 ABI 规定的栈顶虚拟地址，是栈映射的高端开区间边界。
pub const STACK_TOP: usize = 0x3fff_ff0000;
/// 课程规定 argv 最多容纳 32 个参数，计入程序名。
const MAX_ARGC: usize = 32;
/// 单个参数最多携带 255 个 UTF-8 字节，末尾的 NUL 另计。
const MAX_ARG_BYTES: usize = 255;
/// 所有参数及各自终止符的合计预算为一页，即 4096 字节。
const MAX_STRING_BYTES: usize = 4096;

/// 在 S 态构造的初始用户栈；指针字段已经按最终用户虚拟地址编码。
pub struct Frame {
    /// 首次进入用户态时写入 sp 的虚拟地址，遵循 RV64 调用约定的 16 字节对齐。
    pub sp: usize,
    /// 从 sp 起待写入用户栈的连续镜像，包含指针表、填充与字符串。
    pub(crate) bytes: Vec<u8>,
}
impl Frame {
    /// 将参数编码成 RV64 栈帧；非法字符串、参数过多或总长度超预算时返回错误。
    ///
    /// # 参数
    ///
    /// - `args`：按用户 argv 次序排列的参数字节切片，调用期间借用。
    pub fn prepare(args: &[&[u8]]) -> Result<Self, ()> {
        // 先限制指针项数，后续按 argc 计算所需空间才有界。
        if args.len() > MAX_ARGC {
            return Err(());
        }
        // 累计字符串实际占用的字节数，每个末尾 NUL 也占一字节。
        let mut total = 0;
        // 逐个校验原字符串，校验完成之前尚未填写指针表。
        for bytes in args {
            // 长度按字节计；内嵌零会截断 C 字符串，非法 UTF-8 也不能传入。
            if bytes.len() > MAX_ARG_BYTES
                || bytes.contains(&0)
                || core::str::from_utf8(bytes).is_err()
            {
                return Err(());
            }
            total += bytes.len() + 1;
        }
        // 即使每个参数合法，合计超过一页仍须拒绝。
        if total > MAX_STRING_BYTES {
            return Err(());
        }
        // 字符串总量/个数已有限界，所有减法均在 64 KiB 栈内部。
        // argc、argv[argc+1]、envp[0] 共 argc+3 个字，SP 向下对齐 16。
        // 三个额外的字是 argc、argv 终止指针和空 envp；低四位清零得到对齐栈指针。
        let sp = (STACK_TOP - total - (args.len() + 3) * 8) & !15;
        // 字符串≤4096，指针/argc/NULL与对齐合计≤295，必小于8192帧上限和64KiB栈。
        // 整帧先清零，尚未显式写入的字符串终止符和空指针因此已就位。
        let mut bytes = vec![0; STACK_TOP - sp];
        // RV64 栈帧的首个八字节字存 argc，最低地址在 sp。
        bytes[..8].copy_from_slice(&(args.len() as u64).to_le_bytes());
        // cursor 保存下一个字符串的高端边界，以用户虚拟地址计。
        let mut cursor = STACK_TOP;
        // 逆序向低地址放字符串，按原 index 写入 argv，以保留调用者的参数顺序。
        for (index, arg) in args.iter().enumerate().rev() {
            cursor -= arg.len() + 1;
            bytes[cursor - sp..cursor - sp + arg.len()].copy_from_slice(arg);
            // 跳过 argc 所在的第一个字，第 index+1 个字存 argv[index] 的用户地址。
            bytes[(index + 1) * 8..(index + 2) * 8].copy_from_slice(&(cursor as u64).to_le_bytes());
        }
        Ok(Self { sp, bytes })
    }
}
