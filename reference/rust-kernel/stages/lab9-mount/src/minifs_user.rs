//! 由内核挂载和查找。下一步才会接收用户态传来的文件名。

use crate::minifs::MiniFs;
use crate::runtime::KernelCell;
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
