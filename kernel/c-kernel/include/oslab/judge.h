/** @file
 * 课程提供的实验入口。我们先完成对应实验的初始化，再直接调用。
 * 内核选择调用时机；课程对象输出日志与结果，void入口正常返回。
 * 不需要在自己的 trap、调度或资源回收路径填写测试观察记录。 */
#ifndef OSLAB_JUDGE_H
#define OSLAB_JUDGE_H

/** @brief 运行实验“UART输入输出”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_1_testcase(void);
/* 完整UART组依次执行三个TX测试用例和三个RX测试用例，所有入口均返回。 */
/** @brief 运行本组的 6 个公开用例，包括“单字节准确发送”等；返回后可继续调用其他组。 */
void oslab_judge_lab_1_group_uart_testcase(void);
/** @brief UART-01 单字节准确发送。验证单字节发送不丢失也不改变值。 */
void oslab_judge_lab_1_case_uart_tx_single_testcase(void);
/** @brief UART-02 文本发送值与顺序。验证文本发送保留字符值与顺序。 */
void oslab_judge_lab_1_case_uart_tx_ordered_testcase(void);
/** @brief UART-03 长文本完整发送与排空。验证较长日志完整到达且 `flush` 完成待发送字节。 */
void oslab_judge_lab_1_case_uart_tx_long_testcase(void);
/** @brief UART-04 空轮询立即无输入。验证空接收轮询不会阻塞或返回旧字节。 */
void oslab_judge_lab_1_case_uart_rx_empty_testcase(void);
/** @brief UART-05 注入字符消费一次。验证普通输入字符只被消费一次。 */
void oslab_judge_lab_1_case_uart_rx_once_testcase(void);
/** @brief UART-06 顺序注入与一次消费。验证命令字符按顺序且仅消费一次。 */
void oslab_judge_lab_1_case_uart_rx_ordered_testcase(void);
/** @brief 运行实验“工程接口、固件、内核堆与目标平台”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_2_testcase(void);
/* 接口、内核堆和平台边界十一项练习均返回，测试结束后继续正常运行。 */
/** @brief 运行本组的 8 个公开用例，包括“独立外部对象直接调用”等；返回后可继续调用其他组。 */
void oslab_judge_lab_2_group_practice_testcase(void);
/** @brief interfaces.direct 独立外部对象直接调用。观察跨独立对象的参数和返回值。 */
void oslab_judge_lab_2_case_interfaces_direct_testcase(void);
/** @brief interfaces.callback 外部对象同步回调一次。观察同步回调的方向与调用次数。 */
void oslab_judge_lab_2_case_interfaces_callback_testcase(void);
/** @brief interfaces.resource-boundaries 链接资源半开边界。理解资源槽容量、已用长度和可读取字节。 */
void oslab_judge_lab_2_case_interfaces_resource_boundaries_testcase(void);
/** @brief heap.allocate-read 提供堆的合法分配与读回。使用已提供堆，检查对象范围、对齐和真实RAM读写。 */
void oslab_judge_lab_2_case_heap_allocate_read_testcase(void);
/** @brief heap.invalid-preserve 非法堆请求保留存活对象。检查非法堆请求不损坏既存对象。 */
void oslab_judge_lab_2_case_heap_invalid_preserve_testcase(void);
/** @brief heap.exhaust-preserve 堆耗尽保留存活对象。检查真实堆耗尽仍保留存活数据。 */
void oslab_judge_lab_2_case_heap_exhaust_preserve_testcase(void);
/** @brief heap.release-reuse 释放后堆容量可再用。检查释放后的实际容量可再次使用。 */
void oslab_judge_lab_2_case_heap_release_reuse_testcase(void);
/** @brief heap.restore-sie 堆调用保持SIE状态。检查堆调用保留调用前中断开关。 */
void oslab_judge_lab_2_case_heap_restore_sie_testcase(void);
/** @brief 运行本组的 3 个公开用例，包括“给定平台十三字段”等；返回后可继续调用其他组。 */
void oslab_judge_lab_2_group_platform_testcase(void);
/** @brief platform.constants 给定平台十三字段。读取两套框架的十三个给定平台字段。 */
void oslab_judge_lab_2_case_platform_constants_testcase(void);
/** @brief platform.boundaries 七个完整页面边界分类。按完整4KiB页面而非只看起点分类。 */
void oslab_judge_lab_2_case_platform_boundaries_testcase(void);
/** @brief platform.reservations 完整保留区与可用页数。核对保留区集合与可用页数量。 */
void oslab_judge_lab_2_case_platform_reservations_testcase(void);

/** @brief 运行实验“陷阱、时钟与早期用户执行”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_3_testcase(void);
/** @brief 运行本组的 6 个公开用例，包括“U陷阱前后寄存器保持”等；返回后可继续调用其他组。 */
void oslab_judge_lab_3_group_trap_testcase(void);
/** @brief TRAP-01 U陷阱前后寄存器保持。检查未知ecall前后全部通用寄存器保持。 */
void oslab_judge_lab_3_case_trap_registers_testcase(void);
/** @brief TRAP-02 ecall精确前进四字节。检查32位ecall后第一条指令真正执行。 */
void oslab_judge_lab_3_case_trap_sepc_testcase(void);
/** @brief TRAP-03 U ecall分派与正常退出。检查U ecall通过正常分派而非被当成不支持异常。 */
void oslab_judge_lab_3_case_trap_scause_testcase(void);
/** @brief TRAP-04 未知调用返回ENOSYS。未知调用可返回ENOSYS而继续用户执行，并保留同步执行的完整退出状态。 */
void oslab_judge_lab_3_case_trap_bad_syscall_testcase(void);
/** @brief TRAP-05 连续三次调用逐次推进。连续三次陷入均向前执行，并保留同步执行的完整退出状态。 */
void oslab_judge_lab_3_case_trap_continuous_testcase(void);
/** @brief TRAP-06 真实S计时器中断并恢复。检查真实timer事件处理后U计算仍正确完成。 */
void oslab_judge_lab_3_case_trap_s_timer_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行本组的 4 个公开用例，包括“完整库存活页唯一与对齐”等；返回后可继续调用其他组。 */
void oslab_judge_lab_4_group_physical_pages_testcase(void);
/** @brief PHYS01 完整库存活页唯一与对齐。检查活页不被重复交付。 */
void oslab_judge_lab_4_case_phys_unique_testcase(void);
/** @brief PHYS02 真实完整库存耗尽。检查完整库存与真正耗尽。 */
void oslab_judge_lab_4_case_phys_exhaustion_testcase(void);
/** @brief PHYS03 耗尽后唯一空闲页再用。检查回收与再用。 */
void oslab_judge_lab_4_case_phys_reuse_testcase(void);
/** @brief PHYS04 分配器排除完整保留集合。检查所有保留边界。 */
void oslab_judge_lab_4_case_phys_reservations_testcase(void);
/** @brief 运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。 */
void oslab_judge_lab_8_group_message_queue_testcase(void);
/** @brief MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。 */
void oslab_judge_lab_8_case_mq_fifo_testcase(void);
/** @brief 执行C语言变体。MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。 */
void oslab_judge_lab_8_case_mq_fifo_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-01 成功提交顺序与来源FIFO。检查普通消息按成功入队顺序接收，并保留发送者身份。 */
void oslab_judge_lab_8_case_mq_fifo_rust_testcase(void);
/** @brief MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。 */
void oslab_judge_lab_8_case_mq_capacity_testcase(void);
/** @brief 执行C语言变体。MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。 */
void oslab_judge_lab_8_case_mq_capacity_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-02 队列满失败与空位复用。检查队列容量上限、满队列失败和空位重用。 */
void oslab_judge_lab_8_case_mq_capacity_rust_testcase(void);
/** @brief MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。 */
void oslab_judge_lab_8_case_mq_competing_receivers_testcase(void);
/** @brief 执行C语言变体。MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。 */
void oslab_judge_lab_8_case_mq_competing_receivers_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-03 两个等待者唯一消费。检查多个阻塞接收者各消费一条不同消息。 */
void oslab_judge_lab_8_case_mq_competing_receivers_rust_testcase(void);
/** @brief MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。 */
void oslab_judge_lab_8_case_mq_bad_pointer_testcase(void);
/** @brief 执行C语言变体。MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。 */
void oslab_judge_lab_8_case_mq_bad_pointer_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-04 坏指针不入队不消费不阻塞。检查 send/recv 的坏用户指针失败时不改变队列状态。 */
void oslab_judge_lab_8_case_mq_bad_pointer_rust_testcase(void);
/** @brief MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。 */
void oslab_judge_lab_8_case_mq_delete_waiters_testcase(void);
/** @brief 执行C语言变体。MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。 */
void oslab_judge_lab_8_case_mq_delete_waiters_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-05 destroy唤醒全部等待者与旧ID失效。检查 owner 删除队列会唤醒所有阻塞接收者并使队列 ID 失效。 */
void oslab_judge_lab_8_case_mq_delete_waiters_rust_testcase(void);
/** @brief MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。 */
void oslab_judge_lab_8_case_mq_owner_exit_testcase(void);
/** @brief 执行C语言变体。MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。 */
void oslab_judge_lab_8_case_mq_owner_exit_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-06 owner退出自动删除并释放等待者。检查 queue owner 退出会自动销毁其队列并释放等待者。 */
void oslab_judge_lab_8_case_mq_owner_exit_rust_testcase(void);
/** @brief MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。 */
void oslab_judge_lab_10_case_mq_completion_reservation_testcase(void);
/** @brief 执行C语言变体。MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。 */
void oslab_judge_lab_10_case_mq_completion_reservation_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-07 完成队列保留到完整领取。检查完成队列的保留期间限制普通发送，且坏接收不丢失完成事件。 */
void oslab_judge_lab_10_case_mq_completion_reservation_rust_testcase(void);
/** @brief MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。 */
void oslab_judge_lab_10_case_mq_completion_cancel_testcase(void);
/** @brief 执行C语言变体。MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。 */
void oslab_judge_lab_10_case_mq_completion_cancel_c_testcase(void);
/** @brief 执行Rust语言变体。MQ-08 取消通知不终止child。检查删除完成队列只取消通知，不会终止绑定的子任务。 */
void oslab_judge_lab_10_case_mq_completion_cancel_rust_testcase(void);
/** @brief 运行本组的 33 个公开用例，包括“创建删除与重复名称”等；返回后可继续调用其他组。 */
void oslab_judge_lab_9_group_minifs_testcase(void);
/** @brief FILE-01 创建删除与重复名称。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_create_delete_testcase(void);
/** @brief FILE-02 目录满与删除空位复用。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_capacity_testcase(void);
/** @brief FILE-03 整文件覆盖与空覆盖。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_overwrite_testcase(void);
/** @brief FILE-04 短容量读取不修改目标。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_short_read_testcase(void);
/** @brief FILE-05 坏读取目标返回EFAULT。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_bad_read_pointer_testcase(void);
/** @brief FILE-06 坏写入源失败原子性。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_bad_write_pointer_testcase(void);
/** @brief FILE-07 过大写先判容量且原文件不变。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_oversized_write_testcase(void);
/** @brief FILE-08 名称边界与缺名错误。验证文件操作及失败原子性。 */
void oslab_judge_lab_9_case_bad_names_testcase(void);
/** @brief MINIFS-IMAGE-01 魔数错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_magic_testcase(void);
/** @brief MINIFS-IMAGE-02 版本错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_version_testcase(void);
/** @brief MINIFS-IMAGE-03 头长度错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_header_size_testcase(void);
/** @brief MINIFS-IMAGE-04 目录项长度错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_entry_size_testcase(void);
/** @brief MINIFS-IMAGE-05 名称字段宽度错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_name_width_testcase(void);
/** @brief MINIFS-IMAGE-06 目录项数量错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_entry_count_testcase(void);
/** @brief MINIFS-IMAGE-07 数据槽容量错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_slot_size_testcase(void);
/** @brief MINIFS-IMAGE-08 目录表起点错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_table_offset_testcase(void);
/** @brief MINIFS-IMAGE-09 数据起点不一致。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_data_offset_testcase(void);
/** @brief MINIFS-IMAGE-10 镜像声明长度错误。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_image_size_testcase(void);
/** @brief MINIFS-IMAGE-11 头标志非法。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_bad_flags_testcase(void);
/** @brief MINIFS-IMAGE-12 头保留字段非零。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_header_reserved_testcase(void);
/** @brief MINIFS-IMAGE-13 另一头保留字段非零。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_header_reserved1_testcase(void);
/** @brief MINIFS-IMAGE-14 目录项状态非法。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_entry_state_testcase(void);
/** @brief MINIFS-IMAGE-15 已用项名称为空。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_entry_name_length_testcase(void);
/** @brief MINIFS-IMAGE-16 目录项保留字段非零。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_entry_reserved_testcase(void);
/** @brief MINIFS-IMAGE-17 文件长度超槽容量。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_file_too_large_testcase(void);
/** @brief MINIFS-IMAGE-18 名称包含斜杠。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_invalid_name_byte_testcase(void);
/** @brief MINIFS-IMAGE-19 名称尾部未清零。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_name_tail_testcase(void);
/** @brief MINIFS-IMAGE-20 非法数据槽偏移。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_entry_reserved1_testcase(void);
/** @brief MINIFS-IMAGE-21 空闲项含残留字段。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_free_entry_nonzero_testcase(void);
/** @brief MINIFS-IMAGE-22 对齐填充非零。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_alignment_padding_testcase(void);
/** @brief MINIFS-IMAGE-23 两个已用项名称重复。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_duplicate_name_testcase(void);
/** @brief MINIFS-IMAGE-24 镜像截短一字节。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_truncated_image_testcase(void);
/** @brief MINIFS-IMAGE-25 镜像多余尾字节。验证单项镜像损坏被拒且保留旧根。 */
void oslab_judge_lab_9_case_trailing_image_testcase(void);
/** @brief 运行本组的 1 个公开用例，包括“Rust用户库完整文件往返”等；返回后可继续调用其他组。 */
void oslab_judge_lab_9_group_minifs_interop_testcase(void);
/** @brief FILE-09 Rust用户库完整文件往返。检查真正Rust用户facade对学生文件ABI的实际行为。 */
void oslab_judge_lab_9_case_Rust_wrapper_roundtrip_testcase(void);
/** @brief 执行C语言变体。运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。 */
void oslab_judge_lab_8_group_message_queue_c_testcase(void);
/** @brief 执行Rust语言变体。运行本组的 6 个公开用例，包括“成功提交顺序与来源FIFO”等；返回后可继续调用其他组。 */
void oslab_judge_lab_8_group_message_queue_rust_testcase(void);
/* 实验十：完成正常任务、文件、MQ和stdin初始化后调用。 */
/** @brief APP-ABI-02 实际 argv 复制、子任务退出与完成通知。检查双语言应用启动、参数传递与完整完成记录。 */
void oslab_judge_lab_10_case_app_abi_argv_completion_testcase(void);
/** @brief APP-ABI-03 前台单字节输入输出与真实退出。检查前台应用读取与输出单字节。 */
void oslab_judge_lab_10_case_app_abi_foreground_byte_testcase(void);
/** @brief SPAWN-01 多个参数与完成记录。检查启动路径保留多个参数、含空格参数和空串。 */
void oslab_judge_lab_10_case_spawn_multi_argv_testcase(void);
/** @brief SPAWN-03 非空完成队列拒绝启动。检查已有普通消息的队列不能被绑定为完成队列。 */
void oslab_judge_lab_10_case_spawn_queue_empty_testcase(void);
/** @brief SPAWN-02 完成队列所有者检查。检查完成队列只有其拥有者能够用于spawn。 */
void oslab_judge_lab_10_case_spawn_queue_owner_testcase(void);
/** @brief SPAWN-04 前台任务关联期间拒绝再启动。检查一个仍关联子任务的队列不能重复用于spawn。 */
void oslab_judge_lab_10_case_spawn_queue_unbound_testcase(void);
/** @brief SPAWN-06 重复启动前台任务。检查重复前台启动产生不同任务号，且完成消息仅消费一次。 */
void oslab_judge_lab_10_case_spawn_repeated_foreground_testcase(void);
/** @brief SPAWN-05 完成预约期间拒绝普通发送。检查完成通知保留期间拒绝普通发送，消费后恢复使用。 */
void oslab_judge_lab_10_case_spawn_reserved_send_testcase(void);
/** @brief 运行本组的 2 个公开用例，包括“实际 argv 复制、子任务退出与完成通知”等；返回后可继续调用其他组。 */
void oslab_judge_lab_10_group_app_abi_testcase(void);
/** @brief 运行本组的 6 个公开用例，包括“多个参数与完成记录”等；返回后可继续调用其他组。 */
void oslab_judge_lab_10_group_spawn_testcase(void);
/** @brief 运行实验“应用参数、spawn与完成通知”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_10_testcase(void);
/* 实验十一文件交互：正常初始化任务、文件、MQ和stdin后调用。 */
/** @brief SHELL-FILE-01 通过编辑器读写并删除文件。检查 shell 与 editor、cat、rm 组合后，文件字节可完整写入、 */
void oslab_judge_lab_11_case_shell_file_roundtrip_testcase(void);
/** @brief 运行本组的 1 个公开用例，包括“通过编辑器读写并删除文件”等；返回后可继续调用其他组。 */
void oslab_judge_lab_11_group_shell_file_testcase(void);
/* 普通shell错误恢复，含真实耗尽内存与异常子程序。 */
/** @brief 运行本组的 4 个公开用例，包括“程序不存在后恢复前台运行”等；返回后可继续调用其他组。 */
void oslab_judge_lab_11_group_shell_recovery_testcase(void);
/** @brief SHELL-RECOVERY-01 程序不存在后恢复前台运行。检查缺失名称导致spawn失败后，shell仍能接收和执行后续命令。 */
void oslab_judge_lab_11_case_shell_recovery_missing_file_testcase(void);
/** @brief SHELL-RECOVERY-02 非法ELF拒绝后恢复运行。检查非ELF文件拒绝后，没有发布子任务且shell继续运行。 */
void oslab_judge_lab_11_case_shell_recovery_bad_elf_testcase(void);
/** @brief SHELL-RECOVERY-03 真实内存不足后恢复运行。检查创建任务耗尽内存时完整回滚，并恢复前台命令处理。 */
void oslab_judge_lab_11_case_shell_recovery_memory_exhaustion_testcase(void);
/** @brief SHELL-RECOVERY-04 子任务异常结束后恢复shell。检查故障子任务的完成消息被消费后，shell恢复前台输入。 */
void oslab_judge_lab_11_case_shell_recovery_task_trap_testcase(void);
/* 并发综合：纯计算抢占、休眠推进与同VA隔离。 */
/** @brief CONCURRENT-01 纯计算抢占与地址空间隔离。检查并发任务在相同虚拟地址下保持数据与任务进度隔离。 */
void oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase(void);
/** @brief 运行本组的 1 个公开用例，包括“纯计算抢占与地址空间隔离”等；返回后可继续调用其他组。 */
void oslab_judge_lab_11_group_concurrency_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行本组的 2 个公开用例，包括“真实DMA对齐、GPA边界与物理耗尽”等；返回后可继续调用其他组。 */
void oslab_judge_lab_12_group_dma_testcase(void);
/** @brief DMA-01 真实DMA对齐、GPA边界与物理耗尽。正常HAL租约在真实普通页池中的对齐、跨页访问、GPA边界、失败原子性与回收。 */
void oslab_judge_lab_12_case_graphics_dma_alignment_translation_oom_testcase(void);
/** @brief DMA-02 真实设备借用、完成、U请求与回收。正常设备借用期间租约不能释放，真实完成/复位后解除借用；U显示OOM恢复及复制语义。 */
void oslab_judge_lab_12_case_graphics_dma_device_completion_reuse_testcase(void);
/** @brief 运行本组的 8 个公开用例，包括“拒绝非法像素格式”等；返回后可继续调用其他组。 */
void oslab_judge_lab_12_group_frame_boundaries_testcase(void);
/** @brief FRAME-05 拒绝非法像素格式。单独验证不支持的像素格式被拒绝。 */
void oslab_judge_lab_12_case_graphics_frame_invalid_format_testcase(void);
/** @brief FRAME-06 拒绝短缓冲长度。验证帧长度少一个字节也不能被接受。 */
void oslab_judge_lab_12_case_graphics_frame_short_length_testcase(void);
/** @brief FRAME-07 拒绝长缓冲长度。验证接口要求精确长度，而不是只要求缓冲足够大。 */
void oslab_judge_lab_12_case_graphics_frame_long_length_testcase(void);
/** @brief FRAME-08 拒绝零宽。验证零宽度不是可提交的空帧。 */
void oslab_judge_lab_12_case_graphics_frame_zero_width_testcase(void);
/** @brief FRAME-09 拒绝零高。单独验证高度也必须为正。 */
void oslab_judge_lab_12_case_graphics_frame_zero_height_testcase(void);
/** @brief FRAME-10 拒绝超过最大宽度。单独验证宽度上限 1280。 */
void oslab_judge_lab_12_case_graphics_frame_width_over_max_testcase(void);
/** @brief FRAME-11 拒绝超过最大高度。单独验证高度上限 720。 */
void oslab_judge_lab_12_case_graphics_frame_height_over_max_testcase(void);
/** @brief FRAME-12 拒绝不可映射用户区间。在格式、尺寸和长度合法时，验证完整用户可读范围的预检。 */
void oslab_judge_lab_12_case_graphics_frame_unmapped_range_testcase(void);
/** @brief 运行本组的 7 个公开用例，包括“返回后改写缓冲区仍保留蓝色副本”等；返回后可继续调用其他组。 */
void oslab_judge_lab_12_group_graphics_workloads_testcase(void);
/** @brief FRAME-01 返回后改写缓冲区仍保留蓝色副本。检查显示 syscall 已复制用户帧，而非延后读取用户缓冲。 */
void oslab_judge_lab_12_case_graphics_frame_solid_copy_testcase(void);
/** @brief FRAME-02 完整黑白方格帧。检查二维像素位置、stride 和边界处理。 */
void oslab_judge_lab_12_case_graphics_frame_checkerboard_testcase(void);
/** @brief FRAME-03 最小逻辑帧与设备边缘扩展。检查最小合法帧及设备 scanout 尺寸适配。 */
void oslab_judge_lab_12_case_graphics_frame_minimum_testcase(void);
/** @brief FRAME-04 最大帧的完整边界和内部像素。检查最大帧尺寸、边界和像素内容。 */
void oslab_judge_lab_12_case_graphics_frame_maximum_border_testcase(void);
/** @brief INPUT-01 空读保留输出并观察独立任务进展。空队列立即返回，完整输出缓冲保持，并不阻止其他任务。 */
void oslab_judge_lab_12_case_graphics_input_empty_testcase(void);
/** @brief INPUT-02 真实键盘按下释放完整更新。准确返回真实A按下/释放及批次尾记录。 */
void oslab_judge_lab_12_case_graphics_input_keyboard_a_press_release_testcase(void);
/** @brief INPUT-03 真实FIFO溢出与新更新恢复。真实64记录FIFO溢出后准确恢复。 */
void oslab_judge_lab_12_case_graphics_input_overflow_recover_testcase(void);
/** @brief 运行本组的 1 个公开用例，包括“固定ROM真实加载显示与按键响应”等；返回后可继续调用其他组。 */
void oslab_judge_lab_12_group_mgba_testcase(void);
/** @brief MGBA-01 固定ROM真实加载显示与按键响应。真实mGBA加载并执行课程ARM ROM，显示和键盘状态形成蓝/红/蓝反馈。 */
void oslab_judge_lab_12_case_graphics_mgba_rom_load_display_input_testcase(void);
/** @brief 运行本组的 6 个公开用例，包括“真实U只读与NX权限”等；返回后可继续调用其他组。 */
void oslab_judge_lab_4_group_sv39_testcase(void);
/** @brief 运行实验四 Sv39 组的用户 ABI 阶段，需具备真实的用户缓冲读写与等待能力。 */
void oslab_judge_lab_4_group_sv39_abi_testcase(void);
/** @brief SV39-01 真实U只读与NX权限。检查读取、写入和取指权限。 */
void oslab_judge_lab_4_case_vm_permissions_testcase(void);
/** @brief SV39-02 独立地址空间与内核隔离。检查两根与S-only隔离。 */
void oslab_judge_lab_4_case_vm_isolation_testcase(void);
/** @brief SV39-03 热翻译撤销与重映射。检查活跃root撤销立即生效。 */
void oslab_judge_lab_4_case_vm_revoke_testcase(void);
/** @brief SV39-04 销毁回收与旧映射失效。检查真实回收与新空间隔离。 */
void oslab_judge_lab_4_case_vm_destroy_testcase(void);
/** @brief SV39-05 范围映射OOM原子回滚。检查既有路径与新路径的映射事务在真实OOM后，旧映射保持且不新增页资源损失。 */
void oslab_judge_lab_4_case_vm_rollback_testcase(void);
/** @brief SV39-06 跨页copy与非法范围原子拒绝。检查完整预检与非连续PA复制。 */
void oslab_judge_lab_4_case_vm_bad_pointer_testcase(void);
/** @brief 从用户态传入跨页或无权访问的缓冲，检查系统调用在错误路径上保留数据。 */
void oslab_judge_lab_4_case_vm_bad_pointer_abi_testcase(void);
/** @brief 运行本组的 15 个公开用例，包括“C ELF 单任务装载与保护”等；返回后可继续调用其他组。 */
void oslab_judge_lab_5_group_loader_testcase(void);
/** @brief ELF-LOAD-01 C ELF 单任务装载与保护。检查有效 C ELF 完成加载、U 态运行和正常退出。 */
void oslab_judge_lab_5_case_elf_load_c_testcase(void);
/** @brief ELF-LOAD-02 Rust ELF 单任务装载与保护。检查有效 Rust ELF 完成加载、U 态运行和正常退出。 */
void oslab_judge_lab_5_case_elf_load_rust_testcase(void);
/** @brief ELF-LOAD-03 缺少节表仍按程序头装载。检查有效 ELF 缺少 section-header table 时仍能加载运行。 */
void oslab_judge_lab_5_case_elf_sectionless_testcase(void);
/** @brief ELF-LOAD-04 损坏无关节表不影响装载。检查无关且越界的 section-header 元数据不会阻止有效 program header 装载。 */
void oslab_judge_lab_5_case_elf_section_poisoned_testcase(void);
/** @brief ELF-LOAD-05 ELF头截断。检查文件头不完整时 loader 拒绝输入且不创建任务。 */
void oslab_judge_lab_5_case_elf_reject_truncated_header_testcase(void);
/** @brief ELF-LOAD-06 程序头表截断。检查 program-header table 不完整时 loader 会拒绝。 */
void oslab_judge_lab_5_case_elf_reject_truncated_phdr_testcase(void);
/** @brief ELF-LOAD-07 装载段文件字节截断。检查 PT_LOAD 声明范围超过文件内容时 loader 会拒绝。 */
void oslab_judge_lab_5_case_elf_reject_truncated_segment_testcase(void);
/** @brief ELF-LOAD-08 段内存范围溢出。检查 loader 拒绝溢出的 PT_LOAD 内存范围。 */
void oslab_judge_lab_5_case_elf_reject_range_overflow_testcase(void);
/** @brief ELF-LOAD-09 页取整后装载段重叠。检查 loader 拒绝覆盖相同虚拟页的 load segments。 */
void oslab_judge_lab_5_case_elf_reject_overlapping_loads_testcase(void);
/** @brief ELF-LOAD-10 入口不在可执行段。检查 ELF entry 必须落在可执行段中。 */
void oslab_judge_lab_5_case_elf_reject_entry_nonexec_testcase(void);
/** @brief ELF-LOAD-11 非RISC-V机器类型。检查 loader 拒绝其他机器类型的 ELF。 */
void oslab_judge_lab_5_case_elf_reject_wrong_machine_testcase(void);
/** @brief ELF-LOAD-12 拒绝解释器程序头。检查 loader 拒绝动态解释器段。 */
void oslab_judge_lab_5_case_elf_reject_unsupported_interp_testcase(void);
/** @brief ELF-LOAD-13 拒绝动态程序头。检查 loader 拒绝动态链接段。 */
void oslab_judge_lab_5_case_elf_reject_unsupported_dynamic_testcase(void);
/** @brief ELF-LOAD-14 拒绝TLS程序头。检查 loader 拒绝线程本地存储段。 */
void oslab_judge_lab_5_case_elf_reject_unsupported_tls_testcase(void);
/** @brief ELF-LOAD-15 拒绝未知程序头。检查 loader 拒绝未知 program-header 类型。 */
void oslab_judge_lab_5_case_elf_reject_unsupported_unknown_testcase(void);
/** @brief 运行本组的 4 个公开用例，包括“ELF中途耗尽后完整回滚”等；返回后可继续调用其他组。 */
void oslab_judge_lab_5_group_recovery_testcase(void);
/** @brief ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。 */
void oslab_judge_lab_5_case_elf_oom_rollback_testcase(void);
/** @brief 执行C语言变体。ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。 */
void oslab_judge_lab_5_case_elf_oom_rollback_C_testcase(void);
/** @brief 执行Rust语言变体。ELF-RECOVERY-01 ELF中途耗尽后完整回滚。检查 ELF 装载中途物理页耗尽时释放已分配资源。 */
void oslab_judge_lab_5_case_elf_oom_rollback_Rust_testcase(void);
/** @brief ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。 */
void oslab_judge_lab_5_case_elf_load_repeat_testcase(void);
/** @brief ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。 */
void oslab_judge_lab_5_case_elf_physical_reuse_testcase(void);
/** @brief 执行C语言变体。ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。 */
void oslab_judge_lab_5_case_elf_physical_reuse_C_testcase(void);
/** @brief 执行Rust语言变体。ELF-RECOVERY-03 A与B执行页实际复用。检查退出清理后可执行物理页能再次分配。 */
void oslab_judge_lab_5_case_elf_physical_reuse_Rust_testcase(void);
/** @brief ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。 */
void oslab_judge_lab_5_case_elf_new_code_visible_testcase(void);
/** @brief 执行C语言变体。ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。 */
void oslab_judge_lab_5_case_elf_new_code_visible_C_testcase(void);
/** @brief 执行Rust语言变体。ELF-RECOVERY-04 同物理页新代码可见。检查回收页写入 B 的新指令后，取指不会执行旧 A 代码。 */
void oslab_judge_lab_5_case_elf_new_code_visible_Rust_testcase(void);
/** @brief 运行实验“用户ELF校验、装载与恢复”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_5_testcase(void);
/** @brief 运行实验“图形、输入、DMA与mGBA”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_12_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行实验“物理页、Sv39与地址空间隔离”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_4_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行本组的 5 个公开用例，包括“重复启动与安全回收”等；返回后可继续调用其他组。 */
void oslab_judge_lab_11_group_lifecycle_testcase(void);
/** @brief LIFECYCLE-01 重复启动与安全回收。验证九次唯一任务与完整一次性完成。 */
void oslab_judge_lab_11_case_lifecycle_repeated_spawn_testcase(void);
/** @brief LIFECYCLE-02 提前退出后保留唯一完成记录。验证退出早于接收仍保留通知。 */
void oslab_judge_lab_11_case_lifecycle_early_exit_testcase(void);
/** @brief LIFECYCLE-03 删除队列取消通知但保留子任务。删除只取消通知而不杀子任务。 */
void oslab_judge_lab_11_case_lifecycle_delete_cancel_testcase(void);
/** @brief LIFECYCLE-04 所有者退出后的通知取消。owner退出清关联且不终止child。 */
void oslab_judge_lab_11_case_lifecycle_owner_exit_testcase(void);
/** @brief LIFECYCLE-05 任务结束后资源恢复。真实资源容量恢复而不读取私有任务表。 */
void oslab_judge_lab_11_case_lifecycle_resource_baseline_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行本组的 5 个公开用例，包括“字节break与整页撤销”等；返回后可继续调用其他组。 */
void oslab_judge_lab_6_group_brk_testcase(void);
/** @brief BRK-01 字节break与整页撤销。检查 break 可按字节增长/缩小，并在页边界正确分配和释放。 */
void oslab_judge_lab_6_case_brk_byte_page_testcase(void);
/** @brief BRK-02 brk下界上界与失败原子性。检查无效 break 请求不会越界或部分改变 heap。 */
void oslab_judge_lab_6_case_brk_bounds_testcase(void);
/** @brief BRK-03 brk部分增长失败回滚。检查 heap 扩展中途缺少物理页时原子回滚。 */
void oslab_judge_lab_6_case_brk_oom_rollback_testcase(void);
/** @brief BRK-04 跨页用户write与失败无部分输出。检查跨页用户缓冲区读写与截断/溢出错误处理。 */
void oslab_judge_lab_6_case_brk_user_buffer_testcase(void);
/** @brief BRK-05 回收heap页复用并整页清零。检查 task 退出会释放 heap 页，复用该页时清零。 */
void oslab_judge_lab_6_case_brk_exit_hygiene_testcase(void);
/** @brief 运行本组的 7 个公开用例，包括“计算任务完成前被抢占”等；返回后可继续调用其他组。 */
void oslab_judge_lab_7_group_scheduler_testcase(void);
/** @brief SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。 */
void oslab_judge_lab_7_case_sched_preempt_testcase(void);
/** @brief 执行C语言变体。SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。 */
void oslab_judge_lab_7_case_sched_preempt_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-01 计算任务完成前被抢占。验证无syscall计算可被抢占。 */
void oslab_judge_lab_7_case_sched_preempt_Rust_testcase(void);
/** @brief SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。 */
void oslab_judge_lab_7_case_sched_rr_testcase(void);
/** @brief 执行C语言变体。SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。 */
void oslab_judge_lab_7_case_sched_rr_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-02 双方轮转取得进展。验证双方公平取得可观察进度。 */
void oslab_judge_lab_7_case_sched_rr_Rust_testcase(void);
/** @brief SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。 */
void oslab_judge_lab_7_case_sched_sleep_testcase(void);
/** @brief 执行C语言变体。SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。 */
void oslab_judge_lab_7_case_sched_sleep_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-03 相对睡眠期间peer运行且不早醒。验证sleep阻塞期间peer可执行且不早醒。 */
void oslab_judge_lab_7_case_sched_sleep_Rust_testcase(void);
/** @brief SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。 */
void oslab_judge_lab_7_case_sched_idle_testcase(void);
/** @brief 执行C语言变体。SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。 */
void oslab_judge_lab_7_case_sched_idle_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-04 唯一睡眠任务到期恢复。验证只剩sleep任务仍能到deadline后恢复。 */
void oslab_judge_lab_7_case_sched_idle_Rust_testcase(void);
/** @brief SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。 */
void oslab_judge_lab_7_case_sched_input_wait_testcase(void);
/** @brief 执行C语言变体。SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。 */
void oslab_judge_lab_7_case_sched_input_wait_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-05 输入未到时peer进展与read恢复。验证真实read等待输入并不阻止peer。 */
void oslab_judge_lab_7_case_sched_input_wait_Rust_testcase(void);
/** @brief SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。 */
void oslab_judge_lab_7_case_sched_isolation_testcase(void);
/** @brief 执行C语言变体。SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。 */
void oslab_judge_lab_7_case_sched_isolation_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-06 两个用户可写状态互不串扰。验证独立计算进度和同VA数据不混淆。 */
void oslab_judge_lab_7_case_sched_isolation_Rust_testcase(void);
/** @brief SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。 */
void oslab_judge_lab_7_case_sched_reclaim_testcase(void);
/** @brief 执行C语言变体。SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。 */
void oslab_judge_lab_7_case_sched_reclaim_C_testcase(void);
/** @brief 执行Rust语言变体。SCHED-07 退出后切栈再回收并恢复页容量。验证正式Task的exit取低8位得到退出状态，并在离开任务栈和页表后安全回收。 */
void oslab_judge_lab_7_case_sched_reclaim_Rust_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行实验“完整系统、shell与持续运行”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_11_testcase(void);
/* 其余已迁移的测试用例组与单个测试用例：由我们在正常初始化之后选择调用。 */
/** @brief 运行本组的 5 个公开用例，包括“长时场景内存不足回滚与恢复”等；返回后可继续调用其他组。 */
void oslab_judge_lab_11_group_soak_testcase(void);
/** @brief SOAK-01 长时场景内存不足回滚与恢复。检查真实不足及归还后恢复。 */
void oslab_judge_lab_11_case_soak_exhaustion_rollback_and_recovery_testcase(void);
/** @brief SOAK-02 长时重复运行C子任务。检查C重复启动、准确消息与队列清理。 */
void oslab_judge_lab_11_case_soak_repeated_c_testcase(void);
/** @brief SOAK-03 长时重复运行Rust子任务。检查Rust重复启动及同一ABI。 */
void oslab_judge_lab_11_case_soak_repeated_rust_testcase(void);
/** @brief SOAK-04 长时运行后缺失程序恢复。检查长负载后缺项恢复与真实后续cat。 */
void oslab_judge_lab_11_case_soak_missing_entry_recovery_testcase(void);
/** @brief SOAK-05 同次长时运行资源基线恢复。检查同一shell持有时实际可再分配容量。 */
void oslab_judge_lab_11_case_soak_same_run_resource_baseline_testcase(void);
/* 重复装载的独立语言入口，均正常返回。 */
/** @brief 执行C语言变体。ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。 */
void oslab_judge_lab_5_case_elf_load_repeat_C_testcase(void);
/** @brief 执行Rust语言变体。ELF-RECOVERY-02 三次装载运行销毁恢复容量。检查多次成功加载并退出后没有逐次累积资源。 */
void oslab_judge_lab_5_case_elf_load_repeat_Rust_testcase(void);

/* 用户堆、调度、消息和文件分别按实验调用。 */
/** @brief 运行实验“用户堆与brk”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_6_testcase(void);
/** @brief 运行实验“任务调度、阻塞与唤醒”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_7_testcase(void);
/** @brief 运行实验“消息队列”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_8_testcase(void);
/** @brief 运行实验“MiniFS文件系统”的公开测试，全部返回后继续原内核流程。 */
void oslab_judge_lab_9_testcase(void);
/** @brief 运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。 */
void oslab_judge_lab_10_group_completion_testcase(void);
/** @brief 执行C语言变体。运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。 */
void oslab_judge_lab_10_group_completion_c_testcase(void);
/** @brief 执行Rust语言变体。运行本组的 2 个公开用例，包括“完成队列保留到完整领取”等；返回后可继续调用其他组。 */
void oslab_judge_lab_10_group_completion_rust_testcase(void);
#endif
