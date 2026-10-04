#![no_std]
//! Rust原生完整库存周期。这里只持有实际返回页，绝不实现/模拟学生alloc/free。
//! 课程C辅助只负责中文日志与公开断言，不读取学生内部状态。
include!(env!("OSLAB_PHYS_INPUT_LAYOUT_RS"));
unsafe extern "C" {
    fn oslab_page_alloc(pa: *mut u64) -> i32;
    fn oslab_page_free(pa: u64) -> i32;
    fn oslab_judge_text(text: *const u8);
    fn oslab_phys_cycle_begin(index: u32, variant: *const u8);
    fn oslab_phys_cycle_emit(op: u32, status: i32, pa: u64);
    fn oslab_phys_cycle_finish(
        n: u32,
        clean: u32,
        restore: u32,
        restored_free: u32,
        recovered: u32,
        unique: u32,
        reserved: u32,
        exhausted: u32,
        reuse: u32,
        unimplemented: u32,
    );
}
static mut HELD: [u64; INVENTORY_PAGES + 1] = [0; INVENTORY_PAGES + 1];
static mut LIVE: [u8; INVENTORY_PAGES] = [0; INVENTORY_PAGES];
unsafe fn retain(pa: u64) -> bool {
    if pa < START || pa >= END || pa & 4095 != 0 {
        return false;
    }
    let cell = unsafe {
        (&raw mut LIVE)
            .cast::<u8>()
            .add(((pa - START) / 4096) as usize)
    };
    if unsafe { cell.read() } != 0 {
        return false;
    }
    unsafe { cell.write(1) };
    true
}
unsafe fn clear() {
    for i in 0..INVENTORY_PAGES {
        unsafe { (&raw mut LIVE).cast::<u8>().add(i).write(0) }
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_phys_case_run_rust(index: u32) {
    unsafe {
        oslab_phys_cycle_begin(index, c"Rust".as_ptr().cast());
        clear();
    }
    let held = (&raw mut HELD).cast::<u64>();
    let (mut n, mut clean, mut restore, mut restored_free) = (0usize, 0u32, 0usize, 0u32);
    let (mut unique, mut reserved, mut reuse) = (true, true, false);
    let mut last;
    loop {
        let mut pa = 0;
        last = unsafe { oslab_page_alloc(&raw mut pa) };
        unsafe { oslab_phys_cycle_emit(0, last, if last == 0 { pa } else { 0 }) };
        if last != 0 {
            break;
        }
        if pa < START || pa >= END || pa & 4095 != 0 {
            reserved = false;
        } else if unsafe {
            (&raw const LIVE)
                .cast::<u8>()
                .add(((pa - START) / 4096) as usize)
                .read()
        } != 0
        {
            unique = false;
        }
        if !unsafe { retain(pa) } || n > INVENTORY_PAGES {
            break;
        }
        unsafe { held.add(n).write(pa) };
        n += 1;
    }
    let exhausted = last == -12 && n == INVENTORY_PAGES;
    if exhausted {
        let middle = n / 2;
        let chosen = unsafe { held.add(middle).read() };
        let released = unsafe { oslab_page_free(chosen) };
        unsafe { oslab_phys_cycle_emit(1, released, chosen) };
        if released == 0 {
            unsafe {
                (&raw mut LIVE)
                    .cast::<u8>()
                    .add(((chosen - START) / 4096) as usize)
                    .write(0);
                held.add(middle).write(0)
            };
            let mut pa = 0;
            let status = unsafe { oslab_page_alloc(&raw mut pa) };
            unsafe { oslab_phys_cycle_emit(0, status, if status == 0 { pa } else { 0 }) };
            let same = status == 0 && pa == chosen;
            if status == 0 && unsafe { retain(pa) } {
                unsafe { held.add(middle).write(pa) }
            }
            let mut extra = 0;
            let terminal = unsafe { oslab_page_alloc(&raw mut extra) };
            unsafe { oslab_phys_cycle_emit(0, terminal, if terminal == 0 { extra } else { 0 }) };
            reuse = same && terminal == -12;
            if terminal == 0 && unsafe { retain(extra) } {
                unsafe { held.add(n).write(extra) };
                n += 1;
            }
        }
    }
    unsafe { oslab_judge_text(c"[物理页] 开始归还首轮实际取得的自有物理页。\n".as_ptr().cast()) };
    for i in 0..n {
        let pa = unsafe { held.add(i).read() };
        if pa != 0 && unsafe { oslab_page_free(pa) } == 0 {
            clean += 1;
        }
    }
    unsafe {
        oslab_judge_text(c"[物理页] 开始复测：重新申请完整库存至NO_PAGE，再全部归还。\n".as_ptr().cast());
        clear()
    };
    let mut restore_terminal = -5;
    while restore <= INVENTORY_PAGES {
        let mut pa = 0;
        restore_terminal = unsafe { oslab_page_alloc(&raw mut pa) };
        if restore_terminal != 0 || !unsafe { retain(pa) } {
            break;
        }
        unsafe { held.add(restore).write(pa) };
        restore += 1;
    }
    for i in 0..restore {
        if unsafe { oslab_page_free(held.add(i).read()) } == 0 {
            restored_free += 1;
        }
    }
    let recovered =
        restore == INVENTORY_PAGES && restore_terminal == -12 && restored_free as usize == restore;
    unsafe {
        oslab_phys_cycle_finish(
            n as u32,
            clean,
            restore as u32,
            restored_free,
            recovered as u32,
            unique as u32,
            reserved as u32,
            exhausted as u32,
            reuse as u32,
            (last == -38) as u32,
        );
    }
}
