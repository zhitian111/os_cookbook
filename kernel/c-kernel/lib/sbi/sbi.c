/** @file
 * 已提供的 SBI 服务封装：本文件选择 EID/FID，sbi_riscv64.c 负责 ecall。
 * 不转换固件错误码，也不代替内核的陷阱处理或时钟调度逻辑。 */
#include "oslab/framework.h"

#include "sbi_internal.h"

_Static_assert(sizeof(long) == sizeof(uint64_t), "the SBI adapter requires RV64 LP64");
_Static_assert(sizeof(unsigned long) == sizeof(uint64_t), "the SBI adapter requires RV64 LP64");

enum {
    /** SBI BASE 的功能号，由固件接口为“查询固件支持的SBI规范版本”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_SPEC_VERSION = 0,
    /** SBI BASE 的功能号，由固件接口为“查询SBI固件实现标识”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_IMPL_ID = 1,
    /** SBI BASE 的功能号，由固件接口为“查询该固件实现自己的版本”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_IMPL_VERSION = 2,
    /** SBI BASE 的功能号，由固件接口为“探测目标扩展是否可用”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_PROBE_EXTENSION = 3,
    /** SBI BASE 的功能号，由固件接口为“查询处理器厂商编号”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_MVENDORID = 4,
    /** SBI BASE 的功能号，由固件接口为“查询处理器架构编号”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_MARCHID = 5,
    /** SBI BASE 的功能号，由固件接口为“查询处理器实现编号”分配，调用时放入 a6。 */
    OSLAB_SBI_BASE_GET_MIMPID = 6,
    /** SBI TIME 扩展的功能 0，用来设置下一次绝对计时期限。 */
    OSLAB_SBI_TIME_SET_TIMER = 0,
    /** SBI SRST 扩展的功能 0，用来请求系统关机或复位。 */
    OSLAB_SBI_SRST_SYSTEM_RESET = 0,
};

/* BASE 查询只使用 arg0，其余未用参数清零；结果保持 error/value 两字段。 */
/**
 * @brief 在 BASE 扩展中调用 fid，并用公开类型传递固件的两个返回字。
 * @param fid SBI 扩展中的功能编号，放入 a6。
 * @param arg0 第 1 个固件参数字，经 a0 传入，未使用时填零。
 * @return error 对应 a0，value 对应 a1。
 */
static oslab_sbi_word_result_t oslab_sbi_base_result(
    unsigned long fid,
    unsigned long arg0)
{
    /* raw 保存固件 a0、a1 的原始结果；BASE 用不到的五个参数寄存器显式传零。 */
    const struct oslab_sbi_raw_result raw =
        oslab_sbi_arch_call(arg0, 0, 0, 0, 0, 0, fid, OSLAB_SBI_EID_BASE);
    /* result 按 C 的双机器字布局复制应答，value 需在成功后按功能解释。 */
    const oslab_sbi_word_result_t result = {
        .error = raw.error,
        .value = raw.value,
    };
    return result;
}

/**
 * @brief 查询固件支持的SBI规范版本。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
OslabSbiRet oslab_sbi_base_get_spec_version(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_SPEC_VERSION, 0);
}

/**
 * @brief 查询SBI固件实现标识。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_impl_id(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_IMPL_ID, 0);
}

/**
 * @brief 查询该固件实现自己的版本。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_impl_version(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_IMPL_VERSION, 0);
}

/**
 * @brief 探测目标扩展是否可用。
 * @param eid SBI 扩展 ID，或探测接口要查询的目标扩展 ID。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
OslabSbiRet oslab_sbi_base_probe_extension(unsigned long eid)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_PROBE_EXTENSION, eid);
}

/**
 * @brief 查询处理器厂商编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_mvendorid(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_MVENDORID, 0);
}

/**
 * @brief 查询处理器架构编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_marchid(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_MARCHID, 0);
}

/**
 * @brief 查询处理器实现编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_mimpid(void)
{
    return oslab_sbi_base_result(OSLAB_SBI_BASE_GET_MIMPID, 0);
}

/* 传入 time 计数器的绝对期限，不是相对延迟；到期后学生内核处理时钟中断。 */
/**
 * @brief 设置绝对 time 计数截止值，由内核处理随后的 S 态时钟中断。
 * @param absolute_ticks 以 time 计数器为基准的绝对截止 tick。
 * @return error 为零表示固件已接受新的期限。
 */
OslabSbiRet oslab_sbi_time_set_timer(uint64_t absolute_ticks)
{
    /* RV64 一个 a0 就能装下 64 位绝对期限，后续参数位保留为零。 */
    const struct oslab_sbi_raw_result raw = oslab_sbi_arch_call(
        (unsigned long)absolute_ticks,
        0,
        0,
        0,
        0,
        0,
        OSLAB_SBI_TIME_SET_TIMER,
        OSLAB_SBI_EID_TIME);
    return (oslab_sbi_word_result_t){
        .error = raw.error,
        .value = raw.value,
    };
}

/**
 * @brief 先排序内存与 I/O，再请求固件执行系统复位。
 * @param reset_type SRST 复位类别，0 请求关机。
 * @param reset_reason SRST 原因代码，0 表示没有附加原因。
 * @return 正常关机或复位不会返回；失败时可从 error 取得固件错误。
 */
OslabSbiRet oslab_sbi_system_reset(uint32_t reset_type, uint32_t reset_reason)
{
    /* raw 仅在复位调用返回时有效，须从 error 判断固件报告的结果。 */
    struct oslab_sbi_raw_result raw;

    oslab_sbi_arch_fence_iorw();
    raw = oslab_sbi_arch_call(
        (unsigned long)reset_type,
        (unsigned long)reset_reason,
        0,
        0,
        0,
        0,
        OSLAB_SBI_SRST_SYSTEM_RESET,
        OSLAB_SBI_EID_SRST);

    /* 成功的 SRST 同步终止运行，不应返回；若意外返回成功则停留此处。
     * 只有错误结果会回到调用者，调用者可诊断原因。 */
    if (raw.error == OSLAB_SBI_SUCCESS) {
        for (;;) {
            __asm__ volatile("" ::: "memory");
        }
    }
    return (oslab_sbi_word_result_t){
        .error = raw.error,
        .value = raw.value,
    };
}
