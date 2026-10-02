/* ELF、普通物理页分配和调度之前的正常 U 空间功能，由学生内核实现。
 * 课程持有公开片段的 backing 页；映射和进入均走学生的真实功能接口。 */
#ifndef OSLAB_USER_ENTRY_H
#define OSLAB_USER_ENTRY_H
#include <stdint.h>
#define OSLAB_USER_READ UINT64_C(1)
#define OSLAB_USER_WRITE UINT64_C(2)
#define OSLAB_USER_EXECUTE UINT64_C(4)
#define OSLAB_USER_ACCESS UINT64_C(8)
/* 在已初始化、当前没有 U 程序执行的受控空间中增加借用 PA 映射。
 * va、pa 页对齐，bytes 是非零页倍数；permissions 为上述功能权限，
 * 不绑定内部 PTE 位。成功返回 0，失败返回负 errno。
 * 此调用不获取/释放/转移 backing 所有权；run 返回后已有映射仍保留。
 * 同一 VA 再次映射返回 -EEXIST。早期两页准备可使用静态页表；
 * 保留共享高位内核根与陷入时切根均合法，但必须真实创建请求的 U 权限。 */
int32_t oslab_user_map(uint64_t va, uint64_t pa, uint64_t bytes,
                       uint64_t permissions);
/* 同步U执行的正常功能结果，不是学生填的监控结构或CPU/CSR快照。
 * reason=1表示合法exit(93)，status为0..INT32_MAX；reason=2为同步U错误，
 * status是负errno（一般访问错误-14，实际分配不足-12，非法exit参数-22）。 */
struct oslab_user_result {
  int64_t status;
  uint64_t reason;
};
_Static_assert(sizeof(struct oslab_user_result) == 16, "正常U执行结果大小");
/* 在此前user_map准备的借用空间同步执行并恢复调用前S根/栈/整数保存现场。
 * entry为用户区域内2字节对齐地址；sp为该区域内16字节对齐栈顶。
 * out指向调用者有效、对齐且可写的S对象；NULL、未初始化、非法参数-22，
 * 已有U执行中-16。rc<0代表尚未进入U且out不变；rc=0仅实际终止并返回后，
 * out给出正常exit或同步错误。返回不能跳过故障指令后继续该U上下文。
 * 内核事前安装正常trap。此服务不前置普通页分配、ELF、调度或write。 */
int32_t oslab_user_run(uint64_t entry, uint64_t sp,
                       struct oslab_user_result *out);
/* 在 entry、初始 sp 进入已准备空间，不返回。内核先初始化陷阱处理。
 * 未知调用返回 -ENOSYS 并精确前进四字节；exit(93) 消费 a0 并正常终止，
 * 不能返回 U。这里不产生测试快照，也不要求学生调用日志/观察回调。 */
_Noreturn void oslab_user_enter(uint64_t entry, uint64_t sp);
/* 课程普通入口由内核直接调用，完成后返回调用者。 */
void oslab_judge_lab_3_testcase(void);
void oslab_judge_lab_3_group_trap_testcase(void);
void oslab_judge_lab_3_case_trap_registers_testcase(void);
void oslab_judge_lab_3_case_trap_sepc_testcase(void);
void oslab_judge_lab_3_case_trap_scause_testcase(void);
void oslab_judge_lab_3_case_trap_bad_syscall_testcase(void);
void oslab_judge_lab_3_case_trap_continuous_testcase(void);
void oslab_judge_lab_3_case_trap_s_timer_testcase(void);
#endif
