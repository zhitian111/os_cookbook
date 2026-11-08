//! 生产文件全部从同一链接MiniFS读取。测试镜像是调用者临时借用，
//! 测试返回并卸载后，必须显式重新挂载生产根，不能借fallback隐藏悬空引用。
unsafe extern "C" {
    /// 生产 MiniFS 镜像在内核虚拟空间的首字节，由链接脚本定义。
    static __ramdisk_start: u8;
    /// 链接器标记的有效镜像结尾，排除资源槽预留的剩余空间。
    static __ramdisk_used_end: u8;
}
/// 返回镜像的内核基址与有效字节数，供挂载时验证完整格式。
pub fn ramdisk() -> (usize, usize) {
    // 取链接符号的地址，得到槽的起点。
    let start = &raw const __ramdisk_start as usize;
    // 开区间末端减去起点就是实际数据长度。
    let end = &raw const __ramdisk_used_end as usize;
    (start, end.checked_sub(start).expect("链接MiniFS有效范围"))
}
/// 把内核链接的生产镜像设为正常运行时的 MiniFS 根。
pub fn mount_production() {
    // start 作为可写镜像借用，length 限制根访问的范围。
    let (start, length) = ramdisk();
    // 挂载必须成功才可从文件系统查找用户程序。
    let rc = unsafe { crate::minifs_user::oslab_minifs_mount(start as *mut u8, length as u64) };
    assert_eq!(rc, 0, "生产MiniFS挂载");
}
