/** @file
 * ELF、普通物理页分配和调度之前的正常 U 空间功能，由学生内核实现。
 * 课程持有公开片段的 backing 页；映射和进入均走学生的真实功能接口。 */
#ifndef OSLAB_USER_ENTRY_H
#define OSLAB_USER_ENTRY_H
#include <stdint.h>
/** 课程权限字的第 0 位表示读。将 1 左移 0 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_USER_READ UINT64_C(1)
/** 课程权限字的第 1 位表示写。将 1 左移 1 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_USER_WRITE UINT64_C(2)
/** 课程权限字的第 2 位表示执行。将 1 左移 2 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_USER_EXECUTE UINT64_C(4)
/** 课程权限字的第 3 位表示用户态访问。将 1 左移 3 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_USER_ACCESS UINT64_C(8)
/* 在当前没有U程序执行的受控空间中建立借用PA映射。
 * va、pa 页对齐，bytes 是非零页倍数；permissions 为上述功能权限，
 * 不绑定内部 PTE 位。成功返回 0，失败返回负 errno。
 * 失败保持原有映射，不留下本次新增映射或消耗页表资源。
 * run返回不隐含撤销映射；重复VA仍返回-EEXIST。
 * 此调用不获取/释放/转移 backing 所有权。早期两页准备可使用静态页表；
 * 保留共享高位内核根与陷入时切根均合法，但必须真实创建请求的 U 权限。 */
/**
 * @brief 在早期受控用户空间映射借用的物理页，不取得 backing 所有权。
 * @param va 请求位置的用户虚拟地址，映射与撤销时须页对齐。
 * @param pa 基础页的物理首地址，按页对齐。
 * @param bytes 此次操作的字节数。
 * @param permissions 课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
 * @return 成功为 0，失败返回负 errno 并保留原有映射。
 */
int32_t oslab_user_map(uint64_t va, uint64_t pa, uint64_t bytes,
                       uint64_t permissions);
/** 同步U执行的正常功能结果，不是学生填的监控结构或CPU/CSR快照。
 * reason=1表示合法exit(93)，status为0..INT32_MAX；reason=2为同步U错误，
 * status是负errno（一般访问错误-14，实际分配不足-12，非法exit参数-22）。 */
struct oslab_user_result {
  /** 正常为退出状态，异常为负 errno。 */
  int64_t status;
  /** 结束原因的 ABI 标签，1 为 exit，2 为同步异常。 */
  uint64_t reason;
};
_Static_assert(sizeof(struct oslab_user_result) == 16, "正常U执行结果大小");
/* 在此前user_map准备的借用空间同步执行并恢复调用前S根/栈/整数保存现场。
 * entry为用户区域内2字节对齐地址；sp为该区域内16字节对齐栈顶。
 * out指向调用者有效、对齐且可写的S对象；NULL、未初始化、非法参数-22，
 * 已有U执行中-16。rc<0代表尚未进入U且out不变；rc=0仅实际终止并返回后，
 * out给出正常exit或同步错误。返回不能跳过故障指令后继续该U上下文。
 * 内核事前安装正常trap。此服务不前置普通页分配、ELF、调度或write。 */
/**
 * @brief 从给定入口和栈同步进入准备好的早期 U 空间，结束后恢复 S 现场。
 * @param entry 用户入口的虚拟字节地址，须满足指令对齐。
 * @param sp 用户初始栈顶虚拟地址，按 16 字节对齐。
 * @param out 接收实际 U 态终止状态和原因的 S 态可写对象。
 * @return 成功回到 S 为 0，未开始执行为负 errno 且保持 out。
 */
int32_t oslab_user_run(uint64_t entry, uint64_t sp,
                       struct oslab_user_result *out);
/* 在 entry、初始 sp 进入已准备空间，不返回。内核先初始化陷阱处理。
 * 未知调用返回 -ENOSYS 并精确前进四字节；exit(93) 消费 a0 并正常终止，
 * 不能返回 U。这里不产生测试快照，也不要求学生调用日志/观察回调。 */
/**
 * @brief 从指定用户 PC、栈顶进入已经准备好的地址空间。
 * @param entry 用户入口的虚拟字节地址，须满足指令对齐。
 * @param sp 用户初始栈顶虚拟地址，按 16 字节对齐。
 * @note 成功进入 U 态后不返回此调用处。
 */
_Noreturn void oslab_user_enter(uint64_t entry, uint64_t sp);
/* 课程普通入口由内核直接调用，完成后返回调用者。 */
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
#endif
