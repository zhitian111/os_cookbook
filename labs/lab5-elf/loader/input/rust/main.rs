#![no_std]
#![no_main]
use oslab_syscall::{oslab_rust_sys_exit as exit,oslab_rust_sys_write as write};
static MESSAGE:&[u8]=b"oslab rust user elf\n";
static mut INITIAL:u64=0x1234;
static mut ZEROED:[u8;4097]=[0;4097];
#[unsafe(no_mangle)]
pub extern "C" fn _start()->! {
    unsafe {
        if core::ptr::read_volatile(&raw const INITIAL)!=0x1234 {exit(11)}
        let base=(&raw const ZEROED).cast::<u8>();
        for i in 0..4097 {if base.add(i).read_volatile()!=0 {exit(12)}}
        core::ptr::write_volatile(&raw mut INITIAL,0x1235);
        core::ptr::write_volatile((&raw mut ZEROED).cast::<u8>(),1);
        exit(if write(1,MESSAGE.as_ptr(),MESSAGE.len() as u64)==MESSAGE.len() as i64 {0}else{13})
    }
}
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>)->! {unsafe{exit(1)}}
