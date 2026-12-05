//! 按 elf_validate 给出的段表逐页复制，再放用户栈。用户从未得到写代码页的权限。

use crate::elf_validate::{self, Image};
use crate::physical_pages as pages;
use crate::sv39::{self, Permissions};
use crate::user_copy;
use alloc::boxed::Box;

const STACK_TOP: usize = crate::abi::USER_STACK_TOP as usize;
const STACK_LOW: usize = STACK_TOP - crate::abi::USER_STACK_SIZE as usize;
const STACK_PAGES: usize = (STACK_TOP - STACK_LOW) / pages::PAGE_SIZE;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    Elf(elf_validate::Error),
    Arguments,
    Memory(sv39::Error),
    Copy(user_copy::Error),
    Rollback,
}

/// 交给任务的私有地址空间和初始寄存器。Box 让空间对象在任务转移时仍有固定地址。
pub struct LoadedProgram {
    pub(crate) space: Box<sv39::Space>,
    pub entry: usize,
    pub initial_sp: usize,
}

impl LoadedProgram {
    fn prepare_segments(&mut self, file: &[u8], image: &Image) -> Result<(), Error> {
        for segment in &image.loads {
            for va in (segment.va..segment.page_end).step_by(pages::PAGE_SIZE) {
                // 到了 BSS，整页都没有文件数据。saturating_sub 把差值留在 0。
                let within = va - segment.va;
                let n = segment
                    .file_size
                    .saturating_sub(within)
                    .min(pages::PAGE_SIZE);
                let source = if n == 0 {
                    &[]
                } else {
                    let offset = segment.offset + within;
                    &file[offset..offset + n]
                };
                self.space
                    .map_new_page(va, segment.permissions, source)
                    .map_err(Error::Memory)?;
            }
        }
        Ok(())
    }

    /// 这段程序还未运行，或任务已经切回内核根。取走 self，保证不会接着用旧空间。
    pub fn release(mut self) -> Result<(), Error> {
        self.space.release_pages().map_err(|_| Error::Rollback)
    }
}

pub fn load(file: &[u8]) -> Result<LoadedProgram, Error> {
    let image = elf_validate::parse(file).map_err(Error::Elf)?;
    let heap = crate::user_brk::UserHeap::from_image(&image).ok_or(Error::Arguments)?;
    let space = sv39::Space::new(Some(heap)).map_err(Error::Memory)?;
    let mut pending = LoadedProgram {
        space,
        entry: image.entry,
        // argc、argv[0]、envp[0] 都是 0，再留 8 字节让 sp 对齐。
        initial_sp: STACK_TOP - 32,
    };
    // 装到一半出错，问号先结束这个闭包。外层还能取回 pending，把已经装好的页一起归还。
    let result = (|| {
        pending.prepare_segments(file, &image)?;
        pending
            .space
            .map_user_range_atomic(STACK_LOW, STACK_PAGES, Permissions::READ_WRITE)
            .map_err(Error::Memory)?;
        user_copy::copy_out(&pending.space, pending.initial_sp, &[0; 32]).map_err(Error::Copy)
    })();
    if let Err(error) = result {
        pending.release()?;
        return Err(error);
    }
    Ok(pending)
}
