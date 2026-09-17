//! 固定课程平台数据，供已提供库和学生代码读取；它不实现驱动或内存管理算法。
//! 地址、大小以字节计，频率以 Hz 计，RAM_END 是 RAM 总包络的排他上界。
//! 这些总范围不等于可分配页范围，实际分配还需排除固件、镜像及各保留区。
/// QEMU virt 的 RAM 位于物理地址 0x80000000，低地址另有设备窗口。
pub const RAM_BASE: u64 = 2147483648;
/// 课程虚拟机配置 256 MiB RAM，此值以字节表示。
pub const RAM_SIZE: u64 = 268435456;
/// RAM 基址加容量得到 0x90000000，最后一个合法字节在它前面。
pub const RAM_END: u64 = 2415919104;
// UART0 为 QEMU virt 的 16550 兼容 MMIO 设备；中断号是设备源编号。
/// 固定平台将第一台 16550 串口的 MMIO 首寄存器放在物理地址 0x10000000。
pub const UART0_BASE: u64 = 268435456;
/// 设备树给 UART0 保留 0x100 字节窗口，访问寄存器时仍按字节定位。
pub const UART0_SIZE: u64 = 256;
/// UART 的输入时钟为 3.6864 MHz，用于串口波特率的分频计算。
pub const UART0_INPUT_CLOCK_HZ: u64 = 3686400;
/// 平台中断控制器为 UART0 分配的设备源编号为 10。
pub const UART0_INTERRUPT: u32 = 10;
// RTC 的基准和时钟模式与 qemu.toml 一致，设备空间长度不等于寄存器数量。
/// QEMU virt 实时时钟的物理 MMIO 基址是 0x101000。
pub const RTC_BASE: u64 = 1052672;
/// RTC 的平台地址窗口占一页，即 0x1000 字节。
pub const RTC_SIZE: u64 = 4096;
/// 课程 QEMU 将 RTC 固定从 2000 年元旦零时起算，便于复现实验时间。
pub const RTC_BASE_TIME: &str = "2000-01-01T00:00:00";
/// 跟随虚拟机时钟推进 RTC，使它与虚拟机运行进度相对应。
pub const RTC_CLOCK: &str = "vm";
/// 按课程 QEMU 配置关闭额外漂移修正。
pub const RTC_DRIFTFIX: &str = "none";
// 定时器 tick 每秒 10,000,000；换算时间时不要与 UART 输入时钟混用。
/// 平台 timebase-frequency 为 10 MHz，故每 tick 为 100 ns。
pub const TIMEBASE_FREQUENCY_HZ: u64 = 10000000;
