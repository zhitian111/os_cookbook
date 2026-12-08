/** @file
 * @brief 一次陷阱可能来自正在运行的任务，也可能来自内核单独执行的用户程序。先看谁正在用这张栈。
 */

#include "services.h"

extern void oslab_trap_entry(void);

void oslab_trap_dispatch(struct trap_frame *frame);

void oslab_pre_user_return(struct trap_frame *frame);

/** @brief oslab_printf 的 %x 只接收 unsigned int。把完整的 64 位数分成 16 个十六进制数字。 */
static void print_csr(uint64_t value) {
    char text[16];
    for (unsigned i = 0; i < sizeof text; i++) {
        text[15 - i] = "0123456789abcdef"[value & 15];
        value >>= 4;
    }
    uart_write(text, sizeof text);
}

/** @brief 先留下原始现场，再决定是结束用户程序还是让内核停下来。 */
void trap_report(const struct trap_frame *frame) {
    oslab_printf("[%s 态陷阱] scause=0x", frame->sstatus & 0x100 ? "S" : "U");
    print_csr(frame->scause);
    oslab_printf(" sepc=0x");
    print_csr(frame->sepc);
    oslab_printf(" stval=0x");
    print_csr(frame->stval);
    oslab_uart_put('\n');
}

/** @brief 内核正在用自己的栈，令 sscratch 为零。进入 U 态以前才把内核栈顶填进去。 */
void trap_install(void) {
    __asm__ volatile("csrw stvec,%0\ncsrw sscratch,zero" ::"r"(oslab_trap_entry) : "memory");
}

/** @brief a7 是调用号，a0 既传第一个参数又收返回值。只有 exit 不再回到用户程序。 */
static void syscall(struct trap_frame *frame) {
    uint64_t number = frame->x[17];
    int64_t result;
    /* ecall 占 4 字节。即使调用号未知，也要跳到它后面。 */
    frame->sepc += 4;
    switch (number) {
    case OSLAB_SYS_EXIT:
        task_exit_current((uint8_t)frame->x[10], 1);
    case OSLAB_SYS_BRK:
        result = (int64_t)oslab_space_brk(task_current_space(), frame->x[10]);
        break;
    case OSLAB_SYS_SLEEP:
        result = task_sleep(frame);
        break;
    case OSLAB_SYS_YIELD:
        result = 0;
        break;
    case OSLAB_SYS_READ:
        result = read_input(frame->x[10], frame->x[11], frame->x[12]);
        break;
    case OSLAB_SYS_WRITE:
        result = write_output(frame->x[10], frame->x[11], frame->x[12]);
        break;
    case OSLAB_SYS_MQ_CREATE:
    case OSLAB_SYS_MQ_SEND:
    case OSLAB_SYS_MQ_RECV:
    case OSLAB_SYS_MQ_DESTROY:
        result = mq_syscall(frame);
        break;
    case OSLAB_SYS_FILE_CREATE:
    case OSLAB_SYS_FILE_DELETE:
    case OSLAB_SYS_FILE_READ:
    case OSLAB_SYS_FILE_WRITE:
        result = minifs_syscall(frame);
        break;
    case OSLAB_SYS_SPAWN:
        result = spawn(frame);
        break;
    case OSLAB_SYS_DISPLAY_SUBMIT:
    case OSLAB_SYS_INPUT_READ:
        result = graphics_syscall(frame);
        break;
    default:
        result = -OSLAB_ENOSYS;
        break;
    }

    /* 换栈之前把返回值写入原来的帧。任务再被选中，汇编就从这里恢复 a0。 */
    frame->x[10] = (uint64_t)result;
    if (number == OSLAB_SYS_YIELD || number == OSLAB_SYS_INPUT_READ)
        task_yield_current();
}

/* 时钟可能打断任意指令。只有确认是来自 U 态的 ecall，才能把 sepc 向前移四字节。 */
void oslab_trap_dispatch(struct trap_frame *frame) {
    /* 先让 user_entry.c 检查这是不是由 oslab_space_execute 进入的程序。 */
    if (user_handle_trap(frame))
        return;
    if (frame->scause == ((UINT64_C(1) << 63) | 5))
        task_timer();
    else if (frame->scause == 8 && !(frame->sstatus & 0x100))
        syscall(frame);
    else {
        trap_report(frame);
        if (!(frame->sstatus & 0x100) && !(frame->scause >> 63) && task_current_id())
            task_exit_current(128 + (int32_t)(frame->scause & 255), 2);
        kernel_fail("无法处理这次陷阱");
    }
}

void oslab_pre_user_return(struct trap_frame *frame) {
    /* 进入 U 态以前才检查是否用完了时间片。单独执行的小程序不参与轮转。 */
    if (!user_running())
        task_before_user_return(frame);
}
