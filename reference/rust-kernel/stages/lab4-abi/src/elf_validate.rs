//! 先读文件头和程序头，记下真正要装的段。此时还没有申请用户页。

use crate::abi;
use crate::physical_pages::PAGE_SIZE;
use crate::sv39::{self, Permissions};
use alloc::vec::Vec;

const ELF_HEADER: usize = 64;
const PROGRAM_HEADER: usize = 56;
const MAX_HEADERS: usize = 16;
const PT_NULL: u32 = 0;
const PT_LOAD: u32 = 1;
const PT_PHDR: u32 = 6;
const PT_GNU_STACK: u32 = 0x6474_e551;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Error;

/// offset 和 file_size 描述文件里的字节。va 到 page_end 是实际要映射的整页范围。
pub struct Segment {
    pub offset: usize,
    pub file_size: usize,
    pub va: usize,
    pub page_end: usize,
    pub permissions: Permissions,
}

pub struct Image {
    pub entry: usize,
    pub loads: Vec<Segment>,
}

// 文件起点不一定对齐。调用前先确认文件头或这一个程序头完整，再按小端序读字段。
fn u16_at(b: &[u8], offset: usize) -> u16 {
    u16::from_le_bytes(b[offset..offset + 2].try_into().unwrap())
}
fn u32_at(b: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(b[offset..offset + 4].try_into().unwrap())
}
fn word_at(b: &[u8], offset: usize) -> usize {
    u64::from_le_bytes(b[offset..offset + 8].try_into().unwrap()) as usize
}

fn read_segment(header: &[u8], size: usize) -> Result<Segment, Error> {
    // ELF 把 R 放在第 2 位、X 放在第 0 位，不能照抄到 PTE。
    let permissions = match u32_at(header, 4) {
        4 => Permissions::READ,
        5 => Permissions::READ_EXECUTE,
        6 => Permissions::READ_WRITE,
        _ => return Err(Error),
    };
    let offset = word_at(header, 8);
    let va = word_at(header, 16);
    let file_size = word_at(header, 32);
    let memory_size = word_at(header, 40);
    let align = word_at(header, 48);

    // 核对两个不同的末端。文件可以不提供数据，内存里的段却不能是空的。
    if file_size > memory_size
        || memory_size == 0
        || offset.checked_add(file_size).ok_or(Error)? > size
    {
        return Err(Error);
    }
    let end = va.checked_add(memory_size).ok_or(Error)?;
    if va < sv39::USER_START || end > abi::BRK_MAXIMUM as usize || va % PAGE_SIZE != 0 {
        return Err(Error);
    }
    if align > 1 && (!align.is_power_of_two() || va % align != offset % align) {
        return Err(Error);
    }

    // 整个段都在栈下保护页之前。最后一页的空余部分同样不能盖住时钟和串口。
    let page_end = end.div_ceil(PAGE_SIZE) * PAGE_SIZE;
    if sv39::DEVICE_PAGES
        .iter()
        .any(|pa| (va..page_end).contains(pa))
    {
        return Err(Error);
    }
    Ok(Segment {
        offset,
        file_size,
        va,
        page_end,
        permissions,
    })
}

/// 只装载 PT_LOAD。程序头表可以包含另外三种已知的描述项。
pub fn parse(file: &[u8]) -> Result<Image, Error> {
    if file.len() < ELF_HEADER
        || file[..7] != *b"\x7fELF\x02\x01\x01"
        || u16_at(file, 16) != 2
        || u16_at(file, 18) != 243
        || u32_at(file, 20) != 1
        || u16_at(file, 52) as usize != ELF_HEADER
        || u16_at(file, 54) as usize != PROGRAM_HEADER
    {
        return Err(Error);
    }

    let entry = word_at(file, 24);
    let start = word_at(file, 32);
    let count = u16_at(file, 56) as usize;
    if !(1..=MAX_HEADERS).contains(&count) || start < ELF_HEADER {
        return Err(Error);
    }
    let end = start.checked_add(count * PROGRAM_HEADER).ok_or(Error)?;
    let headers = file.get(start..end).ok_or(Error)?;

    let mut loads: Vec<Segment> = Vec::new();
    for header in headers.chunks_exact(PROGRAM_HEADER) {
        match u32_at(header, 0) {
            PT_NULL | PT_PHDR | PT_GNU_STACK => continue,
            PT_LOAD => {}
            _ => return Err(Error),
        }
        let segment = read_segment(header, file.len())?;
        // 已收下的各段非空，按地址递增。只需与前一个段比较。
        if loads.last().is_some_and(|prev| prev.page_end > segment.va) {
            return Err(Error);
        }
        loads.push(segment);
    }

    // 每个段的文件字节数不大于内存大小。入口落入 RX 页的补零区仍然不合格。
    let in_code = loads.iter().any(|s| {
        s.permissions == Permissions::READ_EXECUTE && (s.va..s.va + s.file_size).contains(&entry)
    });
    if entry % 2 != 0 || !in_code {
        return Err(Error);
    }
    Ok(Image { entry, loads })
}
