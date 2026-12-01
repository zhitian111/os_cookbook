//! 挂载和卸载由 S 态发起。用户程序只能按名字创建、删除、读写文件。
//! 这一层检查用户地址，再把内核里的字节交给 MiniFs。

use crate::runtime::KernelCell;
use crate::minifs::{Error as FsError, MiniFs};
use crate::sv39::Space;
use crate::user_copy::{self, Direction};
use oslab_abi as abi;

const NAME_MAX: usize = abi::MINIFS_NAME_BYTES as usize;

/// 内核记住镜像的位置和布局。内存由挂载者提供，不能把借来的切片一直存在全局变量里。
struct MountedImage {
    address: usize,
    bytes: usize,
    count: usize,
    ordinary_capacity: usize,
}

static ROOT: KernelCell<Option<MountedImage>> = KernelCell::new(None);

/// 在一次操作里独占当前根。未挂载时直接返回 ENOENT，卸载后也不会自动挂回旧镜像。
pub(crate) fn with_root<T>(
    action: impl FnOnce(&mut MiniFs<'_>) -> Result<T, i64>,
) -> Result<T, i64> {
    ROOT.with(|root| {
        let mounted = root.as_ref().ok_or(abi::ENOENT)?;
        // 挂载约定保证内存仍然有效。只在本轮操作中借出切片，闭包结束就归还。
        let image =
            unsafe { core::slice::from_raw_parts_mut(mounted.address as *mut u8, mounted.bytes) };
        let mut fs = MiniFs {
            image,
            count: mounted.count,
            ordinary_capacity: mounted.ordinary_capacity,
        };
        action(&mut fs)
    })
}

/// 挂载一份可写镜像。新镜像格式有误时，保留原来的根。
///
/// # Safety
/// 非空的 image 须指向一段可读写的连续内存，长度为 image_bytes，在挂载期间保持有效。
/// 换根时要等文件操作结束。挂载后不得从别处同时修改这段内存。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_minifs_mount(image: *mut u8, image_bytes: u64) -> i32 {
    if image.is_null()
        || image_bytes > isize::MAX as u64
        || image.addr().checked_add(image_bytes as usize).is_none()
    {
        return -abi::EINVAL as i32;
    }
    let bytes = unsafe { core::slice::from_raw_parts_mut(image, image_bytes as usize) };
    let Ok(fs) = MiniFs::init(bytes) else {
        return -abi::EINVAL as i32;
    };

    // 前面的检查都只看新镜像。到这里才准备好替换原来的根。
    let mounted = MountedImage {
        address: image as usize,
        bytes: image_bytes as usize,
        count: fs.count,
        ordinary_capacity: fs.ordinary_capacity,
    };
    ROOT.with(|root| *root = Some(mounted));
    0
}

/// 解除借用。镜像本身归调用者，内核不负责释放。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_minifs_unmount() -> i32 {
    ROOT.with(|root| *root = None);
    0
}

/// 借出文件在镜像中的起点和实际长度。失败时把有效的输出清为空指针和 0。
///
/// # Safety
/// 非空名称指针对应 name_bytes 字节可读内存。两个输出位置须对齐、可写，且与镜像分离。
/// 文件被修改、换根或卸载以后，不能继续使用查到的指针。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_minifs_lookup(
    name: *const u8,
    name_bytes: u64,
    out_file: *mut *const u8,
    out_bytes: *mut u64,
) -> i32 {
    if out_file.is_null() || out_bytes.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe {
        out_file.write(core::ptr::null());
        out_bytes.write(0);
    }
    if name_bytes == 0 || name_bytes > NAME_MAX as u64 || name.is_null() {
        return -abi::EINVAL as i32;
    }
    let name = unsafe { core::slice::from_raw_parts(name, name_bytes as usize) };
    // 有无挂载只影响能不能找到文件，不能把非法名称误报成文件不存在。
    if !crate::minifs::valid_name(name) {
        return -abi::EINVAL as i32;
    }
    with_root(|fs| {
        let file = fs
            .lookup(name)
            .map_err(|_| abi::EINVAL)?
            .ok_or(abi::ENOENT)?;
        unsafe {
            out_file.write(file.as_ptr());
            out_bytes.write(file.len() as u64);
        }
        Ok(())
    })
    .map_or_else(|e| -e as i32, |_| 0)
}

fn fs_error(error: FsError) -> i64 {
    match error {
        FsError::Name => abi::EINVAL,
        FsError::NotFound => abi::ENOENT,
        FsError::TooLarge => abi::EFBIG,
        FsError::Duplicate => abi::EEXIST,
        FsError::NoSpace => abi::ENOSPC,
        _ => abi::EINVAL,
    }
}

/// 先检查字节数，再复制。名字里哪些字符合法，由文件系统做判断。
fn copy_name(
    space: &Space,
    pointer: usize,
    length: u64,
) -> Result<([u8; NAME_MAX], usize), i64> {
    if length == 0 {
        return Err(abi::EINVAL);
    }
    if length > NAME_MAX as u64 {
        return Err(abi::ENAMETOOLONG);
    }
    let length = length as usize;
    let mut name = [0; NAME_MAX];
    user_copy::copy_in(space, pointer, &mut name[..length]).map_err(user_copy::Error::errno)?;
    Ok((name, length))
}

/// a0 和 a1 给出名称和长度。读写时 a2 指向用户缓冲区，a3 是可接收或要写入的字节数。
pub fn dispatch(number: usize, arguments: [usize; 4]) -> Result<usize, i64> {
    if crate::task::current_id().is_none() {
        return Err(abi::EFAULT);
    }
    with_root(|fs| {
        crate::task::with_current_space(|space| {
            let (name, length) = copy_name(space, arguments[0], arguments[1] as u64)?;
            let name = &name[..length];
            let pointer = arguments[2];
            let extent = arguments[3];
            match number {
                abi::SYS_FILE_CREATE => {
                    fs.create(name).map_err(fs_error)?;
                    Ok(0)
                }
                abi::SYS_FILE_DELETE => {
                    fs.delete(name).map_err(fs_error)?;
                    Ok(0)
                }
                abi::SYS_FILE_READ => {
                    let contents = fs.lookup(name).map_err(fs_error)?.ok_or(abi::ENOENT)?;
                    // 整份放不下时，一个字节也不写。
                    if extent < contents.len() {
                        return Err(abi::EMSGSIZE);
                    }
                    user_copy::copy_out(space, pointer, contents)
                        .map_err(user_copy::Error::errno)?;
                    Ok(contents.len())
                }
                abi::SYS_FILE_WRITE => {
                    if extent > fs.capacity(name).map_err(fs_error)? {
                        return Err(abi::EFBIG);
                    }
                    // 先检查所有源页。文件操作期间不抢占，所以复制到第二页时，原先的映射仍然有效。
                    user_copy::validate(space, pointer, extent, Direction::ReadFromUser)
                        .map_err(user_copy::Error::errno)?;
                    fs.write_validated(name, extent, |output| {
                        user_copy::copy_in(space, pointer, output)
                            .expect("写文件时源页面的映射发生了变化");
                    })
                    .map_err(fs_error)?;
                    Ok(0)
                }
                _ => unreachable!(),
            }
        })
    })
}
