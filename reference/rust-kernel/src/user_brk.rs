//! user_heap per-address-space eager user heap; raw syscall returns break addresses.

use crate::elf_validate::Image;
use crate::physical_pages::{self as pages, Owner};
use crate::runtime_space::RuntimeSpace;
use crate::sv39::Permissions;

/// 用户堆按字节计，实际增减的映射单位取物理分配器的 4 KiB 页。
const PAGE: usize = pages::PAGE_SIZE;
/// 堆最高可达用户栈下方保护页的低边界，避免堆栈相撞。
const MAX_BREAK: usize = 0x3fff_fdf000;

/// 记录一个用户空间的初始与当前字节堆顶，页表仍是已分配页面的真实来源。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct UserHeap {
    /// 允许缩堆的下界；brk 不能侵入已装载的程序段。
    initial: usize,
    /// 向调用者报告的精确字节地址，可以位于最后一个映射页中间。
    current: usize,
}

impl UserHeap {
    /// 原始 U 空间的正常堆起点；不需要构造 ELF 或读取测试 case。
    /// 调用者先完成代码/栈准备，逻辑堆从独立的页对齐起点开始。
    /// 从给定布局边界建立空堆，不满足地址和对齐约束时返回 None。
    ///
    /// # 参数
    ///
    /// - `initial`：初始用户堆顶的虚拟字节地址，同时限定最小可接受 brk。
    pub(crate) fn from_start(initial: usize) -> Option<Self> {
        (initial >= crate::sv39::USER_START && initial <= MAX_BREAK && initial % PAGE == 0)
            .then_some(Self {
                initial,
                current: initial,
            })
    }

    /// 由已验证 LOAD 段的页末推导堆起点，为该映像建立初始堆元数据。
    ///
    /// # 参数
    ///
    /// - `image`：已通过程序头校验的 ELF 映像描述。
    pub fn from_image(image: &Image) -> Option<Self> {
        // Image只能由校验器构造：LOAD按VA递增且页区间不重叠，
        // 最后一段的page_end已经是整份程序的最大页边界。
        Self::from_start(image.loads.last()?.page_end as usize)
    }

    /// 逐页撤销半开区间中的堆映射并归还物理页，起止点须在页边界。
    ///
    /// # 参数
    ///
    /// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
    /// - `start`：待释放的首个用户堆页虚拟地址。
    /// - `end`：需要处理的虚拟区间末端，不包含该地址。
    fn release_range(space: &mut RuntimeSpace, start: usize, end: usize) {
        // 这些数据页属于该地址空间的用户编号，回收时核对同一身份。
        let owner = Owner::User(space.user);
        // 从 start 到 end 之前的每个页首各撤销一次。
        for address in (start..end).step_by(PAGE) {
            // 先清除实际用户叶，再把获得的物理页基址用于归还库存。
            let frame = space.unmap_user_page(address).expect("owned heap leaf");
            pages::release(frame, owner).expect("owned heap frame");
        }
    }

    /// Return requested break on success, otherwise the unchanged old break.
    /// Each newly acquired page is zeroed by physical_page before the RW/U/NX leaf is
    /// visible. A failed multi-page request unwinds its entire new prefix.

    /// 按字节调整堆顶，成功返回请求值，请求失败则返回旧堆顶。
    ///
    /// # 参数
    ///
    /// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
    /// - `requested`：请求的新用户堆顶，以虚拟字节地址计；传零只查询。
    pub fn change(&mut self, space: &mut RuntimeSpace, requested: usize) -> usize {
        // 保存旧字节位置，便于失败返回和计算原映射末端。
        let old = self.current;
        // 请求零只查询堆顶；等于旧值同样没有映射变化。
        if requested == 0 || requested == old {
            return old;
        }
        // 不可缩入初始程序段或长入固定栈保护区，两种都保留旧值。
        if requested < self.initial || requested > MAX_BREAK {
            return old;
        }
        // 两个break已在用户堆上界内，按页向上取整不可能溢出。
        // 原堆顶向上取整得到已覆盖的页末。
        let old_end = old.div_ceil(PAGE) * PAGE;
        // 目标堆顶向上取整，确定本次需要映射到的页边界。
        let new_end = requested.div_ceil(PAGE) * PAGE;
        // 超出当前已映射页时补齐零页；缩堆仅释放完全离开新区间的页。
        if new_end > old_end {
            // 任一页无法建立时整段回滚，数值堆顶也保持原值。
            if space
                .map_user_range_atomic(old_end, (new_end - old_end) / PAGE, Permissions::READ_WRITE)
                .is_err()
            {
                return old;
            }
        } else {
            Self::release_range(space, new_end, old_end);
        }
        self.current = requested;
        requested
    }
}

// 受控原始 U 空间与完整 ELF 任务复用同一个 UserHeap/RuntimeSpace 算法。
// 这些是正常功能 C ABI；不收集快照、不暴露分配阶段，也不输出测试 JSON。
/// 为已有句柄安装初始 brk 元数据，重复初始化返回错误。
///
/// # 参数
///
/// - `handle`：公开接口交付的活动地址空间句柄。
/// - `initial`：初始用户堆顶的虚拟字节地址，同时限定最小可接受 brk。
///
/// # Safety
/// 非空 handle 须来自本内核且允许独占修改，initial 为该空间中预留的用户堆起点。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_brk_init(handle: *mut core::ffi::c_void, initial: u64) -> i32 {
    unsafe {
        crate::sv39::memory_api::apply(handle, |object| {
            // 空间已经管理一个堆时，拒绝覆盖其现有边界和所有权。
            if object.heap.is_some() {
                return Err(-17);
            }
            object.heap = Some(UserHeap::from_start(initial as usize).ok_or(-22)?);
            Ok(())
        })
    }
}

/// 在指定空间上调用 brk，返回内核实际接受的字节堆顶。
///
/// # 参数
///
/// - `handle`：公开接口交付的活动地址空间句柄。
/// - `requested`：请求的新用户堆顶，以虚拟字节地址计；传零只查询。
///
/// # Safety
/// 非空 handle 须仍有效，调用者不能同时借用这个空间的页表或堆元数据。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_brk(handle: *mut core::ffi::c_void, requested: u64) -> u64 {
    unsafe {
        crate::sv39::memory_api::with_space_mut(handle, |object| {
            object.brk(requested as usize) as u64
        })
    }
    .unwrap_or(0)
}
