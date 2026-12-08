//! 给每个空间一张根页表。先跟着 walk 找到一张页，再读 unmap_user_page，看怎样原路回去。

use crate::physical_pages::{self as pages, Owner};
use alloc::boxed::Box;
use core::arch::asm;

unsafe extern "C" {
    static __boot_page_tables_start: u8;
}

const V: usize = 1;
const R: usize = 2;
const W: usize = 4;
const X: usize = 8;
const U: usize = 16;
const A: usize = 64;
const D: usize = 128;
const LEAF: usize = R | W | X;
const PPN: usize = (1usize << 44) - 1;

pub(crate) const USER_START: usize = 0x10000;
pub(crate) const DEVICE_PAGES: [usize; 2] = [
    crate::platform::RTC_BASE as usize,
    crate::platform::UART0_BASE as usize,
];
pub(crate) const USER_END: usize = 0x3fff_ff0000;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    InvalidAddress,
    WrongOwner,
    AlreadyMapped,
    NotMapped,
    ForeignTable,
    NoPage,
    Allocator(pages::Error),
    ActiveRoot,
}

/// 只保存 R、W、X。是否可供 U 态访问另查 U 位。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Permissions(u8);

impl Permissions {
    /// 接口用低三位表示 R、W、X。PTE 的第 0 位给了 V，三位权限要左移一位。
    pub(crate) fn from_flags(bits: u64) -> Option<Self> {
        let access = bits & 7;
        if bits & !15 != 0 || bits & 8 == 0 || access == 0 {
            return None;
        }
        // Sv39 不接受可写却不可读的叶项。
        if access & 2 != 0 && access & 1 == 0 {
            return None;
        }
        Some(Self((access << 1) as u8))
    }
    pub const READ: Self = Self(R as u8);
    pub const READ_WRITE: Self = Self((R | W) as u8);
    pub const READ_EXECUTE: Self = Self((R | X) as u8);

    pub const fn bits(self) -> u8 {
        self.0
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Translation {
    pub physical: usize,
    pub permissions: Permissions,
    pub user: bool,
}

/// 查表时只读 pte 就能继续向下。要回头改这一项，还得留下表地址和下标。
#[derive(Clone, Copy, Default)]
struct PathEntry {
    table: usize,
    slot: usize,
    pte: usize,
}

/// 以根页表的物理页首地址区分各个空间。
pub struct Space {
    pub(crate) root: usize,
    pub(crate) task_owned: bool,
    pub(crate) heap: Option<crate::user_brk::UserHeap>,
}

/// 跳过 12 位页内偏移。第 0、1、2 级各取 9 位。
pub(crate) fn vpn(va: usize, level: usize) -> usize {
    (va >> (12 + level * 9)) & 511
}

/// 物理页号在 PTE 中从第 10 位开始，在物理地址中从第 12 位开始。
pub(crate) fn table_physical(pte: usize) -> usize {
    (pte >> 10) << 12
}

pub(crate) fn pointer(pa: usize) -> usize {
    (pa >> 12 << 10) | V
}

fn valid_user_page(va: usize) -> bool {
    (USER_START..USER_END).contains(&va) && va % pages::PAGE_SIZE == 0
}

/// 页首已按 4096 字节对齐。按 usize 寻址，读写一次就能取得或替换整个表项。
fn entry(page: &mut [u8; pages::PAGE_SIZE], slot: usize) -> *mut usize {
    assert!(slot < 512);
    page.as_mut_ptr().cast::<usize>().wrapping_add(slot)
}

fn read(table: usize, slot: usize) -> Result<usize, Error> {
    pages::with_owned(table, Owner::PageTable, |page| unsafe {
        entry(page, slot).read_volatile()
    })
    .map_err(|_| Error::ForeignTable)
}

fn write(table: usize, slot: usize, value: usize) -> Result<(), Error> {
    pages::with_owned(table, Owner::PageTable, |page| unsafe {
        entry(page, slot).write_volatile(value);
    })
    .map_err(|_| Error::ForeignTable)
}

fn empty(table: usize) -> Result<bool, Error> {
    pages::with_owned(table, Owner::PageTable, |page| {
        (0..512).all(|slot| unsafe { entry(page, slot).read_volatile() == 0 })
    })
    .map_err(|_| Error::ForeignTable)
}

fn alloc_table() -> Result<usize, Error> {
    pages::allocate(Owner::PageTable)
        .map_err(Error::Allocator)?
        .ok_or(Error::NoPage)
}

fn free_table(table: usize) -> Result<(), Error> {
    pages::release(table, Owner::PageTable).map_err(Error::Allocator)
}

/// 换根时刷新本 hart 的地址翻译。根不变时，修改映射的函数负责同步。
///
/// # Safety
/// 切换以后，当前代码、栈和即将使用的内核数据仍然可达。
pub(crate) unsafe fn activate_satp(next: usize) {
    let current: usize;
    unsafe { asm!("csrr {}, satp", out(reg) current, options(nostack)) };
    if current != next {
        unsafe { asm!("csrw satp, {}", "sfence.vma zero, zero", in(reg) next, options(nostack)) };
    }
}

/// 回到启动页表。链接符号是高地址，先减去内核直映偏移再取物理页号。
///
/// # Safety
/// 调用者的代码、栈和数据都必须在启动页表中可达。
pub(crate) unsafe fn activate_boot() {
    let root = (&raw const __boot_page_tables_start as usize).wrapping_sub(0xffff_ffbf_8000_0000);
    unsafe { activate_satp((8usize << 60) | (root >> 12)) };
}

impl Space {
    /// 根页最后一个归还。两个仍在使用的空间不会有相同的根页号。
    pub(crate) fn owner(&self) -> Owner {
        Owner::User((self.root / pages::PAGE_SIZE) as u32)
    }

    /// 先建私有根，接好 S 态所需的映射，全部成功以后才把空间交给调用者。
    pub(crate) fn new(heap: Option<crate::user_brk::UserHeap>) -> Result<Box<Self>, Error> {
        let mut space = Box::new(Self {
            root: alloc_table()?,
            task_owned: heap.is_some(),
            heap,
        });
        let result = (|| {
            // 低地址只给时钟和串口留页，不置 U。启动时 RAM 的低地址映射不带过来。
            for pa in DEVICE_PAGES {
                space.map_leaf(pa, pa, R | W)?;
            }
            // 高半区与启动根共用下级表。换根以后仍能取指、用栈、访问页池。
            let boot = &raw const __boot_page_tables_start as *const usize;
            for slot in 256..260 {
                write(space.root, slot, unsafe { boot.add(slot).read_volatile() })?;
            }
            Ok(())
        })();
        if let Err(error) = result {
            space.release_pages()?;
            return Err(error);
        }
        Ok(space)
    }

    /// 取出堆尾记录，借用整个空间修改页表，完成后放回。这样同一时刻只有一份可变借用。
    pub(crate) fn brk(&mut self, requested: usize) -> usize {
        let Some(mut heap) = self.heap.take() else {
            return 0;
        };
        let result = heap.change(self, requested);
        self.heap = Some(heap);
        result
    }

    fn active(&self) -> bool {
        let satp: usize;
        unsafe { asm!("csrr {}, satp", out(reg) satp, options(nostack)) };
        satp & PPN == self.root >> 12
    }

    /// 非叶项也可能发生变化。当前根立即同步，其他根等切换时同步。
    fn sync_if_active(&self) {
        if self.active() {
            unsafe { asm!("sfence.vma zero, zero", options(nostack)) };
        }
    }

    /// 找到映射时交回经过的三项。无效项返回 None，结构不对则返回错误。
    fn walk(&self, va: usize) -> Result<Option<[PathEntry; 3]>, Error> {
        if !(USER_START..USER_END).contains(&va) {
            return Err(Error::InvalidAddress);
        }
        let mut table = self.root;
        let mut path = [PathEntry::default(); 3];
        for level in (0..=2).rev() {
            let slot = vpn(va, level);
            let pte = read(table, slot)?;
            if pte & V == 0 {
                return Ok(None);
            }
            // 这里只建 4 KiB 映射。经过 L2、L1 时，表项必须指向下一级。
            let invalid = if level == 0 {
                pte & LEAF == 0 || pte & W != 0 && pte & R == 0
            } else {
                pte & !((PPN << 10) | V) != 0
            };
            if invalid {
                return Err(Error::ForeignTable);
            }
            path[level] = PathEntry { table, slot, pte };
            table = table_physical(pte);
        }
        Ok(Some(path))
    }

    /// 保留页内偏移。落在同一页的两个相邻字节，物理地址也相邻。
    pub fn lookup_user(&self, va: usize) -> Result<Option<Translation>, Error> {
        Ok(self.walk(va)?.map(|path| Translation {
            physical: table_physical(path[0].pte) | (va & 4095),
            permissions: Permissions((path[0].pte & LEAF) as u8),
            user: path[0].pte & U != 0,
        }))
    }

    pub fn map_user_page(
        &mut self,
        va: usize,
        pa: usize,
        permissions: Permissions,
    ) -> Result<(), Error> {
        if !valid_user_page(va) {
            return Err(Error::InvalidAddress);
        }
        pages::check_owner(pa, self.owner()).map_err(|_| Error::WrongOwner)?;
        self.map_leaf(va, pa, permissions.bits() as usize | U)
    }

    /// 已有映射返回 AlreadyMapped。补中间表时只记下这次新建的分支。
    fn map_leaf(&mut self, va: usize, pa: usize, bits: usize) -> Result<(), Error> {
        if self.lookup_user(va)?.is_some() {
            return Err(Error::AlreadyMapped);
        }

        // 根已经有了，至多再建两张表。每次记下父表、下标和新表的物理地址。
        let mut made = [(0, 0, 0); 2];
        let mut count = 0;
        let mut table = self.root;
        let result = (|| {
            for level in (1..=2).rev() {
                let slot = vpn(va, level);
                let old = read(table, slot)?;
                if old & V != 0 {
                    if old & LEAF != 0 {
                        return Err(Error::ForeignTable);
                    }
                    table = table_physical(old);
                } else {
                    let child = alloc_table()?;
                    if let Err(e) = write(table, slot, pointer(child)) {
                        free_table(child)?;
                        return Err(e);
                    }
                    made[count] = (table, slot, child);
                    count += 1;
                    table = child;
                }
            }
            write(
                table,
                vpn(va, 0),
                // 预置访问位。可写页再置脏位。
                pointer(pa) | bits | A | if bits & W != 0 { D } else { 0 },
            )
        })();
        if result.is_err() {
            // 这里能收到上面闭包里 `?` 返回的错误。按创建的相反次序退回去。
            for &(parent, slot, child) in made[..count].iter().rev() {
                write(parent, slot, 0)?;
                self.sync_if_active();
                free_table(child)?;
            }
        } else {
            self.sync_if_active();
        }
        result
    }

    /// 撤下用户映射并交回数据页的物理地址。还可以拿这张页映到别处。
    pub fn unmap_user_page(&mut self, va: usize) -> Result<usize, Error> {
        if !valid_user_page(va) {
            return Err(Error::InvalidAddress);
        }
        let path = self.walk(va)?.ok_or(Error::NotMapped)?;
        if path[0].pte & U == 0 {
            return Err(Error::NotMapped);
        }
        write(path[0].table, path[0].slot, 0)?;
        self.sync_if_active();

        // 从最下层往上找。还有别人在用同一张表就停。
        for level in 0..2 {
            if !empty(path[level].table)? {
                break;
            }
            write(path[level + 1].table, path[level + 1].slot, 0)?;
            self.sync_if_active();
            free_table(path[level].table)?;
        }
        Ok(table_physical(path[0].pte))
    }

    /// 先处理下级表，再清掉指向它的表项，最后归还下级表本身。
    fn reclaim(&self, table: usize, level: usize) -> Result<(), Error> {
        for slot in 0..512 {
            let pte = read(table, slot)?;
            if pte & V == 0 {
                continue;
            }
            let pa = table_physical(pte);
            if pte & LEAF == 0 {
                if level == 0 {
                    return Err(Error::ForeignTable);
                }
                self.reclaim(pa, level - 1)?;
                write(table, slot, 0)?;
                free_table(pa)?;
            } else {
                if level != 0 {
                    return Err(Error::ForeignTable);
                }
                // 设备页不曾从页池分配，只撤销映射。
                if !DEVICE_PAGES.contains(&pa) {
                    pages::release(pa, self.owner()).map_err(Error::Allocator)?;
                }
                write(table, slot, 0)?;
            }
        }
        Ok(())
    }

    /// 销毁期间不能再通过这个根访存。成功后只剩保存 Space 的对象还要回收。
    pub(crate) fn release_pages(&mut self) -> Result<(), Error> {
        if self.active() {
            return Err(Error::ActiveRoot);
        }
        // 高半区的子树还要给别的根用。这里只去掉自己根表里的指针。
        for slot in 256..260 {
            write(self.root, slot, 0)?;
        }
        self.reclaim(self.root, 2)?;
        free_table(self.root)
    }

    /// 取一张清零的页，先通过高半区填入内容，最后才按指定权限映给用户。
    pub(crate) fn map_new_page(
        &mut self,
        va: usize,
        flags: Permissions,
        source: &[u8],
    ) -> Result<(), Error> {
        if source.len() > pages::PAGE_SIZE {
            return Err(Error::InvalidAddress);
        }
        let owner = self.owner();
        let pa = pages::allocate(owner)
            .map_err(Error::Allocator)?
            .ok_or(Error::NoPage)?;
        let result = pages::with_owned(pa, owner, |page| {
            page[..source.len()].copy_from_slice(source);
        })
        .map_err(Error::Allocator)
        .and_then(|_| self.map_user_page(va, pa, flags));
        if result.is_err() {
            pages::release(pa, owner).map_err(Error::Allocator)?;
        }
        result
    }

    /// 整段要么都建立，要么保持原样。撤销新叶时也要归还新建的空表。
    pub(crate) fn map_user_range_atomic(
        &mut self,
        va: usize,
        count: usize,
        flags: Permissions,
    ) -> Result<(), Error> {
        let end = count
            .checked_mul(4096)
            .and_then(|n| va.checked_add(n))
            .ok_or(Error::InvalidAddress)?;
        if count == 0 {
            return Ok(());
        }
        if !valid_user_page(va) || end > USER_END {
            return Err(Error::InvalidAddress);
        }

        // 先查冲突。即使最后一页已占用，也不必先分配前面的页。
        for address in (va..end).step_by(4096) {
            if self.lookup_user(address)?.is_some() {
                return Err(Error::AlreadyMapped);
            }
        }
        for address in (va..end).step_by(4096) {
            if let Err(error) = self.map_new_page(address, flags, &[]) {
                // 当前这一页交给 map_new_page 善后。我们只退还已经映射的页。
                for committed in (va..address).step_by(4096).rev() {
                    let pa = self.unmap_user_page(committed)?;
                    pages::release(pa, self.owner()).map_err(Error::Allocator)?;
                }
                return Err(error);
            }
        }
        Ok(())
    }

    /// 在本 hart 上使用当前空间的根。
    ///
    /// # Safety
    /// 在切走之前保留这个空间，确保内核代码和栈仍可访问。
    pub unsafe fn activate(&self) {
        unsafe { activate_satp((8usize << 60) | (self.root >> 12)) };
    }
}
