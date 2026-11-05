//! ELF装载事务：格式与参数校验先完成，随后私有空间持有每一页。
//! 页先通过scratch填充，最后以最终权限发布U映射；RX页从未临时成为用户可写页。
//! 失败沿同一Space所有权表撤映射、归还backing；发布任务之前没有外部可见半成品。
use crate::argv_stack;
use crate::elf_validate::{self, Image};
use crate::physical_pages as pages;
use crate::sv39::{self, Permissions};
use crate::user_brk::UserHeap;
use crate::user_copy;
use alloc::boxed::Box;

/// 用户栈的低端虚拟地址；创建栈映射从这一页开始。
const STACK_LOW: usize = argv_stack::STACK_LOW;
/// 栈映射的高端开区间边界，初始帧在它下方。
const STACK_TOP: usize = argv_stack::STACK_TOP;
/// 栈跨越的 4 KiB 页数，由两个虚拟边界之差得出。
const STACK_PAGES: usize = (STACK_TOP - STACK_LOW) / pages::PAGE_SIZE;

/// 保留装载失败发生在哪一步，边界层据此返回对应错误。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 文件内容未通过 ELF 格式校验。
    Elf(elf_validate::Error),
    /// 参数或初始用户内存布局无法表示。
    Arguments,
    /// 页表建立或用户物理页分配失败。
    Memory(sv39::Error),
    /// 将已准备的数据写往用户空间时受检复制失败。
    Copy(user_copy::Error),
    /// 销毁未发布或已退出程序的资源失败。
    Rollback,
}

/// 装载事务成功后交给任务的地址空间及首次运行现场。
pub struct LoadedProgram {
    // 与普通Space API共用唯一所有权对象；Box保证借用句柄在任务移动时地址稳定。
    // 真实页表是唯一backing台账，普通map/unmap与ELF/brk保持同一所有权。
    /// 持有私有页表及其映射；装载失败或任务退出由此对象回收。
    pub(crate) space: Box<crate::sv39::memory_api::Space>,
    /// 第一条用户指令的虚拟地址，来自 ELF 头 e_entry。
    pub entry: usize,
    /// 首次进入 U 态写入 sp 的用户虚拟地址。
    pub initial_sp: usize,
    /// 程序名也计入参数个数，进入 U 态时传给 a0。
    pub argc: usize,
}

impl LoadedProgram {
    /// 把已验证的 LOAD 段逐页填入私有空间，以最终权限发布。
    ///
    /// # 参数
    ///
    /// - `file`：完整的 ELF 文件内容，字段和段数据通过受检偏移读取。
    /// - `image`：已通过程序头校验的 ELF 映像描述。
    fn prepare_segments(&mut self, file: &[u8], image: &Image) -> Result<(), Error> {
        // 校验器已经证明 PHDR/文件/页区间不重叠，且只接受 R、RX、RW。
        // 每页复制文件前缀，其余依赖分配器的零页，因此 BSS 不需要第二次清零。
        // 按照程序头中验证过的次序装入每个 LOAD。
        for index in 0..image.loads.len() {
            // 当前段包含文件偏移、目标虚址、有效文件长度和映射上界。
            let segment = image.loads[index];
            // ELF 权限位按 X=1、W=2、R=4 编码，装载器转成 Sv39 语义权限。
            let permissions = match segment.flags {
                // PF_R 对应只读数据。
                4 => Permissions::READ,
                // PF_R 与 PF_X 组合得到可执行且只读的代码页。
                5 => Permissions::READ_EXECUTE,
                // PF_R 与 PF_W 组合得到可读写的数据页。
                6 => Permissions::READ_WRITE,
                // 格式校验已经排除了其他权限组合。
                _ => unreachable!("ELF_validation checked permissions"),
            };
            // va 从段起点开始，按页推进。
            let mut va = segment.virtual_address as usize;
            // 在向上对齐的段尾之前，每一页都要建立映射，包括纯 BSS 页。
            while va < segment.page_end as usize {
                // 当前页首相对段首的字节位移。
                let within = va - segment.virtual_address as usize;
                // 本页要从文件复制的字节数；进入 BSS 后饱和减法给出零。
                let file_bytes = (segment.file_size as usize)
                    .saturating_sub(within)
                    .min(pages::PAGE_SIZE);
                // 纯 BSS 页使用空源，其余页只复制本页实际存在的文件前缀。
                let source = if file_bytes == 0 {
                    &[][..]
                } else {
                    // 磁盘镜像中的源下标由段的文件起点加上页内进度得到。
                    let offset = segment.offset as usize + within;
                    &file[offset..offset + file_bytes]
                };
                self.space
                    .map_new_page(va, permissions, source)
                    .map_err(Error::Memory)?;
                va += pages::PAGE_SIZE;
            }
        }
        Ok(())
    }

    /// 任务已经离开该根，或创建尚未发布；撤销真实叶子后回收私有表。
    /// 消费程序对象，销毁实际映射并归还由空间持有的资源。
    pub fn rollback(self) -> Result<(), Error> {
        // 借用映射可能替换 ELF 页；销毁实际页表，不能依赖装载时页数。
        // 接管堆上的空间对象，解除任务持有标记以调用销毁接口。
        let mut object = self.space;
        object.task_owned = false;
        // 移交 Box 的所有权，让统一的空间销毁路径完成回收。
        let handle = Box::into_raw(object).cast();
        // 记录公开空间销毁接口的返回码。
        let result = unsafe { crate::sv39::memory_api::oslab_space_destroy(handle) };
        // 零表示回收成功；非零保留为装载器回滚错误。
        if result == 0 {
            Ok(())
        } else {
            Err(Error::Rollback)
        }
    }
}

/// C边界负责区分无参与带参入口；同一装载事务始终支持argc=0。
/// 从给定 ELF 字节和用户所有者编号构建尚未运行的程序。
///
/// # 参数
///
/// - `file`：完整的 ELF 文件内容，字段和段数据通过受检偏移读取。
/// - `args`：按用户 argv 次序排列的参数字节切片，调用期间借用。
/// - `user`：当前私有地址空间的物理数据页所有者编号。
pub fn load(file: &[u8], args: &[&[u8]], user: u32) -> Result<LoadedProgram, Error> {
    // 所有仅依赖输入的拒绝先于根页申请，OOM 回退只处理真实资源。
    // 解析后的映像只含已验证的入口和 LOAD 描述。
    let image = elf_validate::parse(file).map_err(Error::Elf)?;
    // 从 LOAD 末端推导用户堆的起点与边界。
    let heap = UserHeap::from_image(&image).ok_or(Error::Arguments)?;
    // 先在内核内存构造 argv，避免参数错误留下部分用户页。
    let stack = argv_stack::Frame::prepare(args).map_err(|_| Error::Arguments)?;
    // 新根尚未发布，失败时能独立摧毁其私有映射。
    let space = crate::sv39::memory_api::Space::new(user, Some(heap)).map_err(Error::Memory)?;
    // 暂存程序的用户根和入口，全部步骤成功后才转交调度器。
    let mut pending = LoadedProgram {
        space,
        entry: image.entry as usize,
        initial_sp: stack.sp,
        argc: args.len(),
    };
    // 准备中只持有私有根。任何页表/物理页/复制错误都沿同一销毁路径回退。
    // 装入段、栈并写入初始内容作为同一事务收集成功或错误。
    let result = (|| {
        pending.prepare_segments(file, &image)?;
        pending
            .space
            .map_user_range_atomic(STACK_LOW, STACK_PAGES, Permissions::READ_WRITE)
            .map_err(Error::Memory)?;
        user_copy::copy_out(&pending.space, stack.sp, &stack.bytes).map_err(Error::Copy)
    })();
    // 中途失败必须先销毁 pending 已有的页，再返回原步骤错误。
    if let Err(error) = result {
        pending.rollback()?;
        return Err(error);
    }
    Ok(pending)
}
