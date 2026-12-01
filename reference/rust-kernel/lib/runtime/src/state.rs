//! 在一次短调用里借用内核的全局状态。适合页的归属表、就绪队列等小范围操作。

use core::{
    cell::UnsafeCell,
    sync::atomic::{AtomicBool, Ordering},
};

/// `with` 接受一个闭包，闭包可以修改里面的值。调用结束后，下一处代码才能借用。
///
/// `KernelCell` 不关闭中断，也不等正在借用的人归还。要是中断处理程序也会访问同一个对象，
/// 先关中断，或者用 `try_with` 并处理借用失败。睡眠、让出处理器、换栈之前先结束借用。
///
/// `R` 与借用的生命周期无关，不能把指向内部的引用作为返回值带走。
///
/// ```
/// use oslab_runtime::KernelCell;
/// static NEXT: KernelCell<usize> = KernelCell::new(0);
/// let index = NEXT.with(|next| {
///     let i = *next;
///     *next = (i + 1) % 4;
///     i
/// });
/// assert_eq!(index, 0);
/// ```
pub struct KernelCell<T> {
    busy: AtomicBool,
    value: UnsafeCell<T>,
}

// SAFETY: 只有取得 busy 的调用能借出 &mut T，且归还后才能再次取得。
// 若把对象交给另一条执行流，里面的值也必须能转移给它，所以要求 T: Send。
unsafe impl<T: Send> Sync for KernelCell<T> {}

impl<T> KernelCell<T> {
    /// 可以在 static 初始化表达式里直接使用。
    pub const fn new(value: T) -> Self {
        Self {
            busy: AtomicBool::new(false),
            value: UnsafeCell::new(value),
        }
    }

    /// 借用期间再次访问同一对象会触发 panic。能接受借用失败时，改用 `try_with`。
    #[track_caller]
    pub fn with<R>(&self, f: impl FnOnce(&mut T) -> R) -> R {
        self.try_with(f)
            .expect("同一份内核状态尚未归还。请在再次借用前先退出上一次 with")
    }

    /// 已有借用时立即返回 `None`，不会执行 `f`。否则返回 `Some(f(...))`。
    pub fn try_with<R>(&self, f: impl FnOnce(&mut T) -> R) -> Option<R> {
        self.busy
            .compare_exchange(false, true, Ordering::Acquire, Ordering::Relaxed)
            .ok()?;
        let _loan = Loan(&self.busy);
        // SAFETY: 上一步保证独占。闭包返回的 R 不借用 value，随后 _loan 自动归还。
        Some(f(unsafe { &mut *self.value.get() }))
    }
}

struct Loan<'a>(&'a AtomicBool);

impl Drop for Loan<'_> {
    fn drop(&mut self) {
        self.0.store(false, Ordering::Release);
    }
}

#[cfg(test)]
mod tests {
    use super::KernelCell;

    #[test]
    fn reentering_one_cell_does_not_stop_another() {
        let a = KernelCell::new(7);
        let b = KernelCell::new(3);
        a.with(|x| {
            assert_eq!(a.try_with(|_| panic!("重复借用")), None::<()>);
            *x += b.with(|y| *y);
        });
        assert_eq!(a.try_with(|x| *x), Some(10));
    }

    #[test]
    fn an_error_return_ends_the_loan() {
        let value = KernelCell::new([b'A', b'B']);
        let first = value.with(|x| x.get(2).copied().ok_or(-22));
        assert_eq!(first, Err(-22));
        assert_eq!(value.with(|x| x[0]), b'A');
    }
}
