//! MiniFS 四个用户调用的边界：先校验名称与页映射，再操作当前挂载根。
//!
//! 本模块返回公开负 errno；陷阱寄存器解析由 syscall 入口负责。

use crate::minifs::{Error as FsError, MiniFs};
use crate::runtime_space::RuntimeSpace;
use crate::user_copy::{self, Direction};
use oslab_abi as abi;

/// 公开名称长度上限由 MiniFS 的磁盘名称区宽度决定。
const NAME_MAX: usize = abi::MINIFS_NAME_BYTES as usize;

// 挂载状态只有“未挂载”和“借用一份镜像”两种。正常初始化负责mount，
// 不在第一次文件操作中暗中挂载生产镜像；卸载后也不会恢复旧根。
// S态挂载/卸载要求调用者处于无活动文件操作的静止期，U态四调用则整体禁止抢占。
// 只存原始借用描述和已验证几何，不跨C调用保存排他的Rust引用。
/// 当前根只保存镜像基址、有效字节数、槽数与普通容量；卸载时为 None。
static mut ROOT: Option<(usize, usize, usize, usize)> = None;

/// 挂载时校验一次；每次操作才短借用镜像，调用间C持有者仍可观察自己的字节。
/// 几何由mount固定，正常create/delete/write只改变允许修改的字段，保持格式不变量。
/// 在一次内核操作内短借用已挂载根，action 的结果直接返回。
///
/// # 参数
///
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
pub(crate) fn with_root<T>(
    action: impl FnOnce(&mut MiniFs<'_>) -> Result<T, i64>,
) -> Result<T, i64> {
    // 四项均取自挂载时验证过的几何；没有根时返回 ENOENT。
    let (address, bytes, count, ordinary_capacity) = unsafe { ROOT }.ok_or(abi::ENOENT)?;
    // 临时视图只在当前回调中使用，调用结束即释放可变借用。
    let mut fs = MiniFs {
        image: unsafe { core::slice::from_raw_parts_mut(address as *mut u8, bytes) },
        count,
        ordinary_capacity,
    };
    action(&mut fs)
}
/// 正常业务挂载接口：完整校验成功后才发布新根，失败不改旧根与输入。
/// 挂载调用者提供的可写镜像。
///
/// # 参数
///
/// - `image`：调用者保持有效的可写 MiniFS 镜像基址。
/// - `image_bytes`：整个可挂载镜像的有效字节数。
///
/// # Safety
/// image 须在整个挂载期间保持有效；调用者应在没有活动文件操作时切换根。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_minifs_mount(image: *mut u8, image_bytes: u64) -> i32 {
    // 空地址或无法表示的长度不能构成镜像切片。
    if image.is_null() || image_bytes > usize::MAX as u64 {
        return -abi::EINVAL as i32;
    }
    // 从原始地址临时构造镜像视图，验证成功后才保留基址。
    let bytes = unsafe { core::slice::from_raw_parts_mut(image, image_bytes as usize) };
    // 格式校验失败时直接返回，原挂载根仍有效。
    let Ok(fs) = MiniFs::init(bytes) else {
        return -abi::EINVAL as i32;
    };
    unsafe {
        ROOT = Some((
            image as usize,
            image_bytes as usize,
            fs.count,
            fs.ordinary_capacity,
        ));
    }
    0
}
/// 解除根借用，不归还调用者镜像；没有文件描述符或多根对象测试义务。
/// 解除当前根的借用，镜像内存始终由原调用方管理。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_minifs_unmount() -> i32 {
    unsafe {
        *(&raw mut ROOT) = None;
    }
    0
}
/// 返回连续文件内容视图，调用者不得把它跨越修改文件或卸载继续使用。
/// 查找具名文件并借出连续内容及长度。
///
/// # 参数
///
/// - `name`：待查找或修改的单层文件名，以实际字节长度界定。
/// - `name_bytes`：文件名有效字节数，不包含 C 字符串终止符。
/// - `out_file`：成功时接收镜像内文件内容的借用指针。
/// - `out_bytes`：成功时接收文件当前有效内容的字节数。
///
/// # Safety
/// 输入名称和两个输出位置必须有效；修改镜像或卸载后不得使用返回视图。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_minifs_lookup(
    name: *const u8,
    name_bytes: u64,
    out_file: *mut *const u8,
    out_bytes: *mut u64,
) -> i32 {
    // 两个输出槽都要能接收结果，避免只写入地址或长度之一。
    if out_file.is_null() || out_bytes.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe {
        out_file.write(core::ptr::null());
        out_bytes.write(0);
    }
    // 名称不含隐式终止符，给出的非空长度须落在格式上限内。
    if name_bytes == 0 || name_bytes > NAME_MAX as u64 || name.is_null() {
        return -abi::EINVAL as i32;
    }
    // 从调用者指定的范围读取原始名称字节。
    let name = unsafe { core::slice::from_raw_parts(name, name_bytes as usize) };
    with_root(|fs| {
        // 合法但未命中返回 ENOENT，非法名称另报 EINVAL。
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

/// 将内部文件系统错误转换为供分派使用的正 errno。
///
/// # 参数
///
/// - `error`：来自对应子系统的错误枚举值。
fn fs_error(error: FsError) -> i64 {
    // 按照调用者可采取的不同处理动作分别报告错误。
    match error {
        // 名称违反课程格式，返回 EINVAL。
        FsError::Name => abi::EINVAL,
        // 目录无对应活动项，返回 ENOENT。
        FsError::NotFound => abi::ENOENT,
        // 数据超出此文件槽容量，返回 EFBIG。
        FsError::TooLarge => abi::EFBIG,
        // 同名文件已存在，返回 EEXIST。
        FsError::Duplicate => abi::EEXIST,
        // 没有合适的空槽，返回 ENOSPC。
        FsError::NoSpace => abi::ENOSPC,
        // 其余镜像或格式错误统一返回 EINVAL。
        _ => abi::EINVAL,
    }
}

/// 受检复制用户文件名，返回内核缓冲及有效长度。
///
/// # 参数
///
/// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
/// - `pointer`：用户空间内的缓冲区首地址，本接口负责受检复制。
/// - `length`：参与本次检查或传送的有效字节数。
fn copy_name(
    space: &RuntimeSpace,
    pointer: usize,
    length: u64,
) -> Result<([u8; NAME_MAX], usize), i64> {
    // 空名称不对应任何 MiniFS 文件。
    if length == 0 {
        return Err(abi::EINVAL);
    }
    // 超出磁盘名称区时直接报告 ENAMETOOLONG，不读取用户内存。
    if length > NAME_MAX as u64 {
        return Err(abi::ENAMETOOLONG);
    }
    // 通过上限检查后才把外部长度转成本机索引。
    let length = length as usize;
    // 固定缓冲只需容纳允许的最长名称，后续仅使用有效前缀。
    let mut name = [0; NAME_MAX];
    user_copy::copy_in(space, pointer, &mut name[..length]).map_err(user_copy::Error::errno)?;
    Ok((name, length))
}

/// Dispatch one of the four MiniFS calls against the linked production image.
/// This is called only from the U-origin syscall dispatcher after an ecall.
/// 分派按名创建、删除、整文件读取或覆盖四个调用。
///
/// # 参数
///
/// - `number`：用户在 a7 中指定的课程系统调用号。
/// - `arguments`：依次为文件名指针、名字长度、数据缓冲区指针和数据长度或容量。
pub fn dispatch(number: usize, arguments: [usize; 4]) -> Result<usize, i64> {
    // 唯一 trap 分派保持 SIE 关闭，四种文件操作不阻塞；整个借用与复制事务不可抢占。
    // 没有当前任务时无法解释来自用户态的地址。
    if crate::task::current_id().is_none() {
        return Err(abi::EFAULT);
    }
    with_root(|fs| {
        crate::task::with_current_space(|space| {
            // 四个调用使用相同的名称边界；只复制一次，后续只借用这份内核副本。
            // 用前两个寄存器参数一次性复制名称，后续操作借用内核副本。
            let (name, length) = copy_name(space, arguments[0], arguments[1] as u64)?;
            // 只取名称实际长度，补零区不能参与比较。
            let name = &name[..length];
            // 第三个参数是用户数据缓冲的虚拟地址。
            let pointer = arguments[2];
            // 第四个参数是读缓冲容量或要写入的总字节数。
            let extent = arguments[3];
            // 课程系统调用号固定区分四个按名操作。
            match number {
                // 1028 创建空文件，成功返回零。
                1028 => {
                    fs.create(name).map_err(fs_error)?;
                    Ok(0)
                }
                // 1029 删除对应目录项，成功返回零。
                1029 => {
                    fs.delete(name).map_err(fs_error)?;
                    Ok(0)
                }
                // 1030 读出整个文件，返回实际字节数。
                1030 => {
                    // 取得有效数据前缀，文件不存在时保持输出不变。
                    let contents = fs.lookup(name).map_err(fs_error)?.ok_or(abi::ENOENT)?;
                    // 整文件读取要求容量足够，禁止只复制一个前缀。
                    if extent < contents.len() {
                        return Err(abi::EMSGSIZE);
                    }
                    // copy_out先检查完整区间；短缓冲和坏页均不复制任何文件前缀。
                    user_copy::copy_out(space, pointer, contents)
                        .map_err(user_copy::Error::errno)?;
                    Ok(contents.len())
                }
                // 1031 用输入区间覆盖整文件，成功时返回零。
                1031 => {
                    // capacity同时检查名称和存在性，不重复查找或借用整个文件。
                    // 先按实际文件槽容量拒绝过大的写入，保留旧内容。
                    if extent > fs.capacity(name).map_err(fs_error)? {
                        return Err(abi::EFBIG);
                    }
                    user_copy::validate(space, pointer, extent, Direction::ReadFromUser)
                        .map_err(user_copy::Error::errno)?;
                    // 全源区间已验证且本次调用不可抢占，直接复制到槽，最后提交长度。
                    // 不再分配最大32MiB的中间副本；此后映射变化是内核不变量损坏。
                    fs.write_validated(name, extent, |output| {
                        user_copy::copy_in(space, pointer, output)
                            .expect("禁止抢占期间已验证的MiniFS源映射发生变化");
                    })
                    .map_err(fs_error)?;
                    Ok(0)
                }
                // 上一级分派已将调用号限制在这四个值内。
                _ => unreachable!(),
            }
        })
    })
}
