/** @file
 * @brief 从保存的陷阱帧解释中断、异常或用户系统调用。
 */
/* 汇编完整保存现场；这里只决定服务语义。S工作始终关闭SIE。 */
#include "task.h"
/** @brief 由硬件跳入的汇编入口，选取内核栈、保存陷阱帧，最后以 sret 恢复。 */
extern void oslab_trap_entry(void);
/* 检查用户 timespec 并向上换算为 tick，阻塞到期限，恢复后按需写回剩余时间。 */
int64_t task_sleep(struct trap_frame *frame);
/* 检查保存的 scause 与 SPP，将陷阱交给同步用户执行、系统调用或计时处理。 */
void oslab_trap_dispatch(struct trap_frame *frame);
/* 陷阱返回前的 C 入口。本阶段的返回策略在恢复通用寄存器之前生效。 */
void oslab_pre_user_return(struct trap_frame *frame);
/* 设置直接模式 stvec，并按 S 态执行约定将 sscratch 清零。 */
void trap_install(void) {
    __asm__ volatile("csrw stvec,%0\ncsrw sscratch,zero" ::"r"(oslab_trap_entry) : "memory");
}
/**
 * @brief 按 a7 分派用户请求，将续执行地址移过 ecall，并在可返回的调用中填写 a0。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 */
static void syscall(struct trap_frame *frame) {
    /* number：a7（x17）保存的服务号。 */
    uint64_t number = frame->x[17];
    /* result：写回 a0 的有符号结果，负值可编码课程错误。 */
    int64_t result;
    frame->sepc += 4; /* 恰好一次，阻塞恢复后从原来的内核调用继续。 */
    /* a7 指定调用号，以下只转换相应服务需要的寄存器。 */
    switch (number) {
    /* 课程系统调用：终止当前任务并发布退出状态。 */
    case OSLAB_SYS_EXIT:
        /* exit 只取 a0 低八位作为退出值，原因码 1 代表正常结束。 */
        task_exit_current((uint8_t)frame->x[10], 1);
    /* 课程系统调用：查询或调整用户堆。 */
    case OSLAB_SYS_BRK:
        result = (int64_t)oslab_space_brk(task_current_space(), frame->x[10]);
        break;
    /* 课程系统调用：等待指定时间。 */
    case OSLAB_SYS_SLEEP:
        result = task_sleep(frame);
        break;
    /* 课程系统调用：主动让出当前时间片。 */
    case OSLAB_SYS_YIELD:
        result = 0;
        break;
    /* 课程系统调用：从前台标准输入读取。 */
    case OSLAB_SYS_READ:
    /* 课程系统调用：写入标准输出或标准错误。 */
    case OSLAB_SYS_WRITE:
    /* 课程系统调用：创建消息队列。 */
    case 1024:
    /* 课程系统调用：发送普通消息。 */
    case 1025:
    /* 课程系统调用：接收一条消息。 */
    case 1026:
    /* 课程系统调用：删除指定队列。 */
    case 1027:
    /* 课程系统调用：新建普通文件。 */
    case 1028:
    /* 课程系统调用：删除文件。 */
    case 1029:
    /* 课程系统调用：按名读取完整文件。 */
    case 1030:
    /* 课程系统调用：用给定内容改写文件。 */
    case 1031:
    /* 课程系统调用：从 MiniFS 创建前台子任务。 */
    case 1032:
        result = services_syscall(frame);
        break;
    /* 课程系统调用：提交显示帧。 */
    case 1033:
    /* 课程系统调用：读取完整输入更新。 */
    case 1034:
        result = graphics_syscall(frame);
        break;
    /* 未实现系统调用向用户返回 ENOSYS，用户现场仍可继续。 */
    default:
        result = -OSLAB_ENOSYS;
        break;
    }
    frame->x[10] = (uint64_t)result;
    /* 主动 yield 或输入事件轮询返回前让出 CPU，使其他就绪任务得到运行。 */
    if (number == OSLAB_SYS_YIELD || number == 1034)
        task_yield_current();
}
/**
 * @brief 检查保存的 scause 与 SPP，将陷阱交给同步用户执行、系统调用或计时处理。
 * @param frame 陷阱入口保存的通用寄存器和 CSR，scause 指示原因，sstatus.SPP 指示陷入前的特权级。
 */
void oslab_trap_dispatch(struct trap_frame *frame) {
    /* 同步 U 执行器已处理这个事件。时钟路径只更新下一次期限，汇编仍从被打断的位置返回。 */
    if (user_handle_trap(frame))
        return;
    /* scause 位 63 区分中断，低位原因 5 表示 S 态时钟。 */
    if (frame->scause == ((UINT64_C(1) << 63) | 5))
        task_timer();
    /* 原因 8 表示 U 的 ecall，同时确认 SPP 位 8 为零。 */
    else if (frame->scause == 8 && !(frame->sstatus & 0x100))
        syscall(frame);
    /* 普通任务的 U 态同步异常归该任务处理，不应结束整个内核。 */
    else if (!(frame->sstatus & 0x100) && !(frame->scause >> 63) && task_current_id())
        /* 任务故障以 128 加 scause 低八位形成状态，原因码 2 标记异常。 */
        task_exit_current(128 + (int32_t)(frame->scause & 255), 2);
    /* S 态自身异常或未知中断没有可交还的用户任务，报告内核故障。 */
    else
        kernel_fail("未支持的S态陷阱或中断");
}
/**
 * @brief 陷阱返回前的 C 入口。本阶段的返回策略在恢复通用寄存器之前生效。
 * @param frame 汇编即将恢复的现场，sstatus.SPP 给出 sret 的目标特权级，sepc 是恢复执行的地址。
 */
void oslab_pre_user_return(struct trap_frame *frame) {
    /* 同步执行器有自己的续点；调度抢占只在普通任务返回路径处理。 */
    if (!user_running())
        task_before_user_return(frame);
}
