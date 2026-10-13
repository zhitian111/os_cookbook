// SPDX-License-Identifier: MIT
use crate::{console, lab_api};

/// 两张页都通过本章已建立的常驻管理映射访问。
/// kernel_ptr 应返回可读写的内核地址；没有映射时返回空指针。
/// 验证两个独立物理页能经内核管理映射分别写入和归还。
///
/// # 参数
///
/// - `kernel_ptr`：调用者提供的物理页到内核管理映射的转换函数。
///
/// # Safety
/// kernel_ptr 返回的非空指针必须对相应仍持有的物理页可读写。
pub unsafe fn try_pages(kernel_ptr: fn(u64) -> *mut u8) {
    // a 与 b 接收两次申请返回的物理页首地址，不可直接解引用。
    let (mut a, mut b) = (0, 0);
    // 检查第一张页是否申请成功，成功后负责归还。
    let rc = unsafe { lab_api::oslab_page_alloc(&mut a) };
    // 第一页不可用时没有需要清理的资源，报告后返回。
    if rc != 0 {
        // 输出首次分配的错误码，便于定位页池状态。
        let _ = console::oslab_println!("第一页分配失败 rc={}", rc);
        return;
    }
    // 申请第二页以观察两个同时存活的分配是否真正独立。
    let rc = unsafe { lab_api::oslab_page_alloc(&mut b) };
    // 若第二次失败或重复返回同一物理页，只归还已确认的第一张页一次。
    if rc != 0 || a == b {
        // 第二次申请失败时，仍须释放之前成功取得的第一页。
        if rc != 0 {
            // 有明确错误码时报告第二次申请失败。
            let _ = console::oslab_println!("第二页分配失败 rc={}", rc);
        } else {
            // 两次都报告成功却返回相同物理地址，违反独占分配。
            let _ = console::oslab_println!("两次分配得到了同一张页");
        }
        unsafe { lab_api::oslab_page_free(a) };
        return;
    }

    // 通过调用者提供的管理映射把两个物理页转换成内核可访问指针。
    let (first, second) = (kernel_ptr(a), kernel_ptr(b));
    // 两处都能访问才进行对照写读，以免解引用空指针。
    let mapped = !first.is_null() && !second.is_null();
    // 分别写入 A、B 后立即读回，两个不同标记用来识别页别名。
    if mapped {
        unsafe {
            first.write_volatile(b'A');
            second.write_volatile(b'B');
            // 输出两张页的真实字节，方便观察是否被同一次写入覆盖。
            let _ = console::oslab_println!("两页各自读回 {} {}",
                char::from(first.read_volatile()), char::from(second.read_volatile()));
        }
    } else {
        // 没有可用管理映射时跳过指针访问，但仍需释放已申请的页。
        let _ = console::oslab_println!("有一张页找不到管理映射");
    }
    // 归还第一页后由分配器重新管理它，后续不得再用 first 读取。
    let rc = unsafe { lab_api::oslab_page_free(a) };
    // 此后只读仍归我们所有的第二张页。
    // 第一页已成功释放且两页原先都有映射时，仅复查存活的第二页。
    if rc == 0 && mapped {
        // 应仍读得原先写入第二页的 B，说明第一页的归还没有破坏它。
        let byte = unsafe { second.read_volatile() };
        // 显示第二页的读回字节，供学生和先前结果对照。
        let _ = console::oslab_println!("归还第一页后，第二页读回 {}", char::from(byte));
    }
    // 归还失败时报告这一次调用的错误码，以便定位是哪张页未释放。
    if rc != 0 {
        // 保留并报告第一次归还的错误，有助于分清哪次释放失败。
        let _ = console::oslab_println!("第一页归还失败 rc={}", rc);
    }
    // 最后归还第二张页，结束这次体验的页所有权。
    let rc = unsafe { lab_api::oslab_page_free(b) };
    // 归还失败时报告这一次调用的错误码，以便定位是哪张页未释放。
    if rc != 0 {
        // 第二张页的归还失败也单独打印其错误码。
        let _ = console::oslab_println!("第二页归还失败 rc={}", rc);
    }
}
