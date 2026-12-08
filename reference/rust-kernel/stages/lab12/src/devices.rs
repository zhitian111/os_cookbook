//! 固定平台有八个 Virtio 窗口。映射顺序由地址决定，设备类型到运行时再读。
use core::arch::asm;
use crate::runtime::KernelCell;

const OFFSET: usize = 0xffff_ffbf_8000_0000;
const WINDOW: usize = 0xffff_ffc0_8000_0000;
const FIRST: usize = 0x1000_1000;
const COUNT: usize = 8;
// WINDOW 的第 38 至 30 位是 258，另外两级的起始下标都为 0。
const ROOT_SLOT: usize = (WINDOW >> 30) & 0x1ff;

#[repr(align(4096))]
struct Table([usize; 512]);

// 单核启动时先填叶表，最后才把它接到启动根的第 258 项。
static mut L1: Table = Table([0; 512]);
static mut L0: Table = Table([0; 512]);
static READY: KernelCell<bool> = KernelCell::new(false);

unsafe extern "C" {
    static __boot_page_tables_start: u8;
}

fn pointer(va: usize) -> usize {
    (va.wrapping_sub(OFFSET) >> 12 << 10) | 1
}

/// 只建立内核的设备映射。输入和显示的队列等使用时再向页池申请。
pub fn discover() -> Result<(), &'static str> {
    if READY.with(|ready| *ready) {
        return Ok(());
    }
    unsafe {
        let root = &raw const __boot_page_tables_start as *mut usize;
        if root.add(ROOT_SLOT).read_volatile() != 0 {
            return Err("启动根的第 258 项已经在用");
        }
        for i in 0..COUNT {
            let pa = FIRST + i * 4096;
            // V、R、W、A、D。没有 U 和 X。
            (*(&raw mut L0.0))[i] = (pa >> 12 << 10) | 0xc7;
        }
        (*(&raw mut L1.0))[0] = pointer((&raw mut L0.0) as usize);
        root.add(ROOT_SLOT)
            .write_volatile(pointer((&raw mut L1.0) as usize));
        asm!("sfence.vma zero, zero", options(nostack));
    }
    READY.with(|ready| *ready = true);
    Ok(())
}

/// 返回匹配指定 DeviceID 的所有窗口。键盘和 tablet 的 DeviceID 都是 18。
pub fn matching(id: u32) -> impl Iterator<Item = usize> {
    let n = if READY.with(|ready| *ready) { COUNT } else { 0 };
    (0..n).map(|i| WINDOW + 4096 * i).filter(move |address| {
        // 这三个寄存器的偏移分别为 0、4、8。指针每加一就前进四个字节。
        let raw = *address as *const u32;
        unsafe {
            raw.read_volatile() == 0x7472_6976
                && raw.add(1).read_volatile() == 2
                && raw.add(2).read_volatile() == id
        }
    })
}
