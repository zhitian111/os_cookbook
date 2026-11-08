//! 只发现一次设备并缓存MMIO。FDT位于普通RAM，之后的全库存清零不能再读取它。
//! 发现阶段只使用静态页表，不申请普通页；设备队列在真正需要时才创建。
use crate::physical_pages as pages;
use core::arch::asm;
/// 固定平台内核高位别名和物理地址之间的字节差。
const OFFSET: usize = 0xffff_ffbf_8000_0000;
/// 设备窗口的首个内核虚拟地址，槽 i 从这里再偏移 i 页。
const WINDOW: usize = 0xffff_ffc0_8000_0000;
/// 一张 Sv39 表占 4096 字节，可放 512 个八字节 PTE。
#[repr(align(4096))]
struct Table([usize; 512]);
// 单hart启动发现，无任务/中断并发修改这些页表。
/// 设备窗口中间表，根指针通过它找到 L0。
static mut L1: Table = Table([0; 512]);
/// 设备窗口叶表，每个已发现的 MMIO 区间占用一项。
static mut L0: Table = Table([0; 512]);
/// 按设备树发现顺序保存最多八个内核虚拟地址，零表示槽位未使用。
static mut ENDPOINTS: [usize; 8] = [0; 8];
/// 全部端点映射发布后置位，随后复用缓存。
static mut READY: bool = false;
unsafe extern "C" {
    /// 启动汇编保存的 DTB 物理地址，必须先映射再读其内容。
    static oslab_firmware_dtb_phys: usize;
    /// 启动根页表的链接符号；取符号地址即可访问表项。
    static __boot_page_tables_start: u8;
}
/// 把内核别名转成物理页号，再左移 10 位并设置 V，得到非叶 PTE。
///
/// # 参数
///
/// - `va`：设备窗口页表本身的内核高位地址。
fn pointer(va: usize) -> usize {
    (va.wrapping_sub(OFFSET) >> 12 << 10) | 1
}
/// 临时映射 DTB 并解析 virtio-mmio 范围；返回定长数组和有效项数。
fn regions() -> Result<([oslab_virtio_gpu::MmioRegion; 8], usize), &'static str> {
    // 固件传来的是头部的物理字节地址，可能有页内偏移。
    let dtb = unsafe { oslab_firmware_dtb_phys };
    // 清除低 12 位得到包含头部的物理页基址。
    let pa = dtb & !4095;
    // DTB 首字节在该页内的字节位移。
    let offset = dtb - pa;
    // 标准 FDT 头部有 40 字节；若跨页，临时映射连同第二页。
    let header_pages = (offset + 40).div_ceil(4096);
    // 只借足以读固定头的页，尚未信任 DTB 自报的总长度。
    let va = pages::dma_map(pa, header_pages).map_err(|_| "FDT_HEADER_MAP")?;
    // 从页内偏移开始读恰好 40 字节的头部。
    let header = unsafe { core::slice::from_raw_parts((va + offset) as *const u8, 40) };
    // FDT 把总长度以大端 u32 存放在字节 4 到 7。
    let size = u32::from_be_bytes(header[4..8].try_into().unwrap()) as usize;
    pages::dma_unmap(pa, header_pages).map_err(|_| "FDT_HEADER_UNMAP")?;
    // 小于固定头或超过本平台允许的 64 KiB 均拒绝，避免按失真长度映射。
    if !(40..=65536).contains(&size) {
        return Err("FDT_SIZE");
    }
    // 整份 DTB 所跨的页数，包括首尾可能只占用的部分页。
    let count = (offset + size).div_ceil(4096);
    // 重建覆盖整个 DTB 的临时映射，供结构解析使用。
    let va = pages::dma_map(pa, count).map_err(|_| "FDT_BODY_MAP")?;
    // 解析器只获得总长度标明的字节，不看到页末多映射的部分。
    let bytes = unsafe { core::slice::from_raw_parts((va + offset) as *const u8, size) };
    // 先保留解析结果，解除临时映射后再把成功或错误交回。
    let result = oslab_virtio_gpu::virtio_mmio_regions(bytes).map_err(|_| "FDT_PARSE");
    pages::dma_unmap(pa, count).map_err(|_| "FDT_BODY_UNMAP")?;
    result
}
/// 从固件描述建立固定内核设备窗口，成功后可按标准设备 ID 查找。
pub fn discover() -> Result<(), &'static str> {
    // 已经缓存时直接返回，避免再次读取随后可能被复用的 DTB 存储。
    if unsafe { READY } {
        return Ok(());
    }
    pages::dma_root_pte().map_err(|_| "DMA_ROOT")?;
    // count 限制本次实际发现的区间，数组的剩余槽不参与映射。
    let (regions, count) = regions()?;
    unsafe {
        // 根索引 258 源自 WINDOW 的 VPN[2]；该窗口经 L1 的第零项到达 L0。
        let root = &raw const __boot_page_tables_start as *mut usize;
        root.add(258)
            .write_volatile(pointer((&raw mut L1.0) as usize));
        (*(&raw mut L1.0))[0] = pointer((&raw mut L0.0) as usize);
    }
    // slot 既是缓存下标，也是该端点在连续内核窗口中的页序号。
    for (slot, region) in regions[..count].iter().enumerate() {
        // 每个传输窗口恰占一个对齐的 4 KiB MMIO 页；其他形状无法用单项表示。
        if region.base % 4096 != 0 || region.size != 4096 {
            return Err("MMIO_SHAPE");
        }
        unsafe {
            // 4 KiB 页去掉低 12 位得到 PPN，移到 PTE 的第 10 位；0xc7 合并 V、R、W、A、D，只允许 S 态读写 MMIO。
            (*(&raw mut L0.0))[slot] = (region.base as usize >> 12 << 10) | 0xc7;
            asm!("sfence.vma zero, zero", options(nostack));
            ENDPOINTS[slot] = WINDOW + slot * 4096;
        }
    }
    unsafe { READY = true };
    Ok(())
}
/// 筛出魔数、传输版本与设备编号均匹配的 MMIO 基址。
///
/// # 参数
///
/// - `id`：virtio 设备类别编号，例如 GPU 为 16、输入为 18。
pub fn matching(id: u32) -> impl Iterator<Item = usize> {
    // 读寄存器验证存在性；FDT槽位或顺序本身不证明设备存在，也不绑定键盘。
    // 复制已缓存的地址后遍历，迭代器不用持有全局数组借用。
    let endpoints = unsafe { ENDPOINTS };
    endpoints.into_iter().filter(move |address| {
        // 空槽没有映射，跳过以免向零地址发起设备读取。
        if *address == 0 {
            return false;
        }
        // 寄存器按 u32 步进；首三项依次是小端“virt”魔数、现代版本 2 和设备 ID。
        let raw = *address as *const u32;
        unsafe {
            // 前三个 32 位寄存器须依次为小端 ASCII “virt”、传输版本 2 和请求的设备类编号。
            raw.read_volatile() == 0x7472_6976
                && raw.add(1).read_volatile() == 2
                && raw.add(2).read_volatile() == id
        }
    })
}
