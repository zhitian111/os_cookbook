//! 只校验ELF64/RISC-V可执行文件和PT_LOAD，不读section表，不在校验期间申请物理页。
//! 先验证整张PHDR白名单，再验证所有LOAD，避免加载一半才发现格式错误。
use alloc::vec::Vec;
/// 镜像不满足本课程 ELF 子集时返回的格式错误。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Error;

/// 经过边界校验的一条 PT_LOAD 描述。
#[derive(Clone, Copy, Debug)]
pub struct Segment {
    /// 文件内首个待复制字节相对镜像起点的偏移。
    pub offset: u64,
    /// 段在 U 态的起始虚拟地址。
    pub virtual_address: u64,
    /// 需要从文件复制的字节数；其余内存由零页提供。
    pub file_size: u64,
    /// ELF p_flags，R=4、W=2、X=1，供装载时确定 PTE 权限。
    pub flags: u32,
    /// 按页向上对齐的内存末尾，属于开区间边界。
    pub page_end: u64,
}
/// 可用于创建用户进程的最小 ELF 信息。
pub struct Image {
    /// 可执行 LOAD 的文件内容范围内的用户入口地址。
    pub entry: u64,
    /// 按虚拟地址递增、页范围互不重叠的段描述。
    pub(crate) loads: Vec<Segment>,
}
/// 从已检查长度的缓冲区偏移读取一个小端 16 位字段。
///
/// # 参数
///
/// - `b`：已验证边界的 ELF 字节片，按文件规定的小端格式读取。
/// - `offset`：从对应区域首地址起算的字节偏移。
fn u16_at(b: &[u8], offset: usize) -> u16 {
    u16::from_le_bytes(b[offset..offset + 2].try_into().unwrap())
}
/// 从已检查长度的缓冲区偏移读取一个小端 32 位字段。
///
/// # 参数
///
/// - `b`：已验证边界的 ELF 字节片，按文件规定的小端格式读取。
/// - `offset`：从对应区域首地址起算的字节偏移。
fn u32_at(b: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(b[offset..offset + 4].try_into().unwrap())
}
/// 从已检查长度的缓冲区偏移读取一个小端 64 位字段。
///
/// # 参数
///
/// - `b`：已验证边界的 ELF 字节片，按文件规定的小端格式读取。
/// - `offset`：从对应区域首地址起算的字节偏移。
fn u64_at(b: &[u8], offset: usize) -> u64 {
    u64::from_le_bytes(b[offset..offset + 8].try_into().unwrap())
}
/// 检验 ELF64 小端 RISC-V 可执行文件，返回可直接装载的描述或格式错误。
///
/// # 参数
///
/// - `file`：完整的 ELF 文件内容，字段和段数据通过受检偏移读取。
pub fn parse(file: &[u8]) -> Result<Image, Error> {
    // 固定头 64 字节；魔数后指定 64 位、小端和版本 1。类型 2 为可执行，机器号 243 为 RISC-V，程序头每项 56 字节。
    if file.len() < 64
        || file[..7] != *b"\x7fELF\x02\x01\x01"
        || u16_at(file, 16) != 2
        || u16_at(file, 18) != 243
        || u32_at(file, 20) != 1
        || u16_at(file, 52) != 64
        || u16_at(file, 54) != 56
    {
        return Err(Error);
    }
    // e_entry 在 ELF64 头偏移 24，内容是用户虚拟地址。
    let entry = u64_at(file, 24);
    // e_phoff 在偏移 32，记录程序头表在文件中的字节起点。
    let start = u64_at(file, 32);
    // e_phnum 是偏移 56 的 16 位程序头项数。
    let count = u16_at(file, 56) as u64;
    // 项数乘 ELF64 程序头长度后得到表范围；加法溢出说明偏移不可用。
    let end = start.checked_add(count * 56).ok_or(Error)?;
    // 课程至多接受 16 项；程序头表不可覆盖固定头，也不可伸出文件末端。
    if !(1..=16).contains(&count) || start < 64 || end > file.len() as u64 {
        return Err(Error);
    }
    // 从这里开始只在边界已验证的程序头字节片中取项。
    let headers = &file[start as usize..end as usize];
    // 仅支持 NULL、LOAD、PHDR 和 GNU_STACK；其他类型可能要求装载器未实现的处理。
    if headers
        .chunks_exact(56)
        .any(|h| !matches!(u32_at(h, 0), 0 | 1 | 6 | 0x6474_e551))
    {
        return Err(Error);
    }
    // 逐项收集 LOAD，供重叠检查及后续装载。
    let mut loads: Vec<Segment> = Vec::new();
    // p_type 为 1 才占用用户映射，其余允许的元数据项不建页。
    for header in headers.chunks_exact(56).filter(|h| u32_at(h, 0) == 1) {
        // p_offset 是段内容在文件中的字节位置。
        let offset = u64_at(header, 8);
        // p_vaddr 指定目标用户页首地址。
        let va = u64_at(header, 16);
        // p_filesz 是段中已有文件内容的长度。
        let file_size = u64_at(header, 32);
        // p_memsz 包含文件内容和零初始化尾部。
        let memory_size = u64_at(header, 40);
        // p_align 约束文件位置和虚拟位置的同余关系。
        let align = u64_at(header, 48);
        // p_flags 的低三位决定运行时读、写、执行权限。
        let flags = u32_at(header, 4);
        // 文件内容必须装得进非空内存段，且整个源范围都在镜像内。
        if file_size > memory_size
            || memory_size == 0
            || offset
                .checked_add(file_size)
                .is_none_or(|n| n > file.len() as u64)
        {
            return Err(Error);
        }
        // 段的内存开区间终点；先检查加法再做边界比较。
        let end = va.checked_add(memory_size).ok_or(Error)?;
        // LOAD不能碰到用户栈guard；checked_add先于任何slice或页数计算。
        // 低地址保护区与高端用户栈保护页均留空；LOAD 只能占用两者之间的地址。
        if va < 0x10000 || end > 0x3fff_fdf000 {
            return Err(Error);
        }
        // 页起点必须对齐；p_align 大于 1 时须为二次幂，文件偏移和虚址模它相等。
        if va % 4096 != 0 || align > 1 && (!align.is_power_of_two() || va % align != offset % align)
        {
            return Err(Error);
        }
        // 允许只读、读执行、读写三种组合，排除可写可执行页。
        if !matches!(flags, 4 | 5 | 6) {
            return Err(Error);
        }
        // 4095 是 4 KiB 页的低位掩码，加后清低位得到覆盖该段的页末。
        let page_end = end.checked_add(4095).ok_or(Error)? & !4095;
        // 按起点严格递增，且上一段最后一个映射页不得覆盖当前段首。
        if loads
            .last()
            .is_some_and(|old| old.virtual_address >= va || old.page_end > va)
        {
            return Err(Error);
        }
        loads.push(Segment {
            offset,
            virtual_address: va,
            file_size,
            flags,
            page_end,
        });
    }
    // 入口必须落在唯一RX段的真实文件字节内，不能落在BSS、洞或半条指令中。
    // 入口须满足 2 字节指令对齐并落入一个 RX 段的文件内容内；空洞和 BSS 均不可作入口。
    if loads.is_empty()
        || entry % 2 != 0
        || loads
            .iter()
            .filter(|s| {
                s.flags == 5
                    && entry >= s.virtual_address
                    && entry < s.virtual_address + s.file_size
            })
            .count()
            != 1
    {
        return Err(Error);
    }
    Ok(Image { entry, loads })
}
