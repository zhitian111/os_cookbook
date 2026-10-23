/** @file
 * @brief 用户服务之间的内核接口。
 */
/* 文件、IPC及前台进程共同构成用户服务。trap入口已关中断，各事务内不抢占。 */
#ifndef REFERENCE_SERVICES_H
#define REFERENCE_SERVICES_H
#include "kernel.h"
#include "memory.h"
#include "task.h"
/**
 * @brief 实现按名创建、删除、整文件读写，使用用户复制接口验证跨地址空间传输。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 读操作返回实际字节数，其他成功操作为 0，失败为负错误码。
 */
int64_t minifs_syscall(struct trap_frame *frame);
/**
 * @brief 按 a7 处理队列创建、删除、发送与阻塞接收。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 创建成功返回 ID，其他操作成功为 0，失败为负错误码。
 */
int64_t mq_syscall(struct trap_frame *frame);
/**
 * @brief 检查完成队列是否为空、归指定父任务所有，且没有冲突的已有绑定。
 * @param owner 任务或队列的所有者 ID。
 * @param queue 等待或绑定的队列 ID。
 * @return 成功返回 0；失败返回负错误码。
 */
int mq_validate_completion(uint64_t owner, uint64_t queue);
/**
 * @brief 绑定父、子任务和专用队列，为一次退出通知预留位置。
 * @param owner 任务或队列的所有者 ID。
 * @param queue 等待或绑定的队列 ID。
 * @param child 已分配或正在提交的子任务 ID。
 * @return 成功返回 0；失败返回负错误码。
 */
int mq_reserve_completion(uint64_t owner, uint64_t queue, uint64_t child);
/**
 * @brief 按子任务 ID 查找完成绑定的父任务。
 * @param child 已分配或正在提交的子任务 ID。
 * @return 父任务 ID，找不到绑定时为 0。
 */
uint64_t mq_foreground_parent(uint64_t child);
/**
 * @brief 查找子任务专用的完成队列，将退出状态与原因作为一条完成记录发布。
 * @param child 已分配或正在提交的子任务 ID。
 * @param status 任务报告的退出状态。
 * @param reason 终止原因，区分正常退出与用户异常。
 */
void mq_complete_task(uint64_t child, int32_t status, uint32_t reason);
/**
 * @brief 从等待者名单中移除退出任务，销毁归其所有的活动队列。
 * @param id 目标任务的公开 ID。
 */
void mq_task_exit(uint64_t id);
/** @brief 以链接符号标记的实际数据区挂载课程镜像，挂载失败时终止启动。 */
void services_mount_production(void);
#endif
