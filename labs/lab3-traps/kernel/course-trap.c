/* 早期陷阱公开测试：借用课程代码、栈和U程序自己的结果页。
 * 映射、进入、分派、返回全走正常API；不使用ELF、调度或学生监控hook。 */
#include "../include/user-entry.h"
#include "../../support/judge/protocol.h"
#include <stddef.h>
struct Page { uint64_t words[512]; };
static struct Page code __attribute__((aligned(4096)));
static struct Page stack __attribute__((aligned(4096)));
static volatile struct Page result __attribute__((aligned(4096)));
static int mapped[3];
extern int64_t oslab_course_input_copy(const char *, void *, size_t);
static const char *ids[]={"trap.registers","trap.sepc","trap.scause","trap.bad-syscall","trap.continuous","trap.s-timer"};
static const char *names[]={0,0,0,0,0,0};
static uint64_t physical(const volatile void *p) {
    /* 只换算课程自身静态页，不读取或修改学生的页表。 */
    return (uint64_t)p-UINT64_C(0xffffffbf80000000);
}
static int prepare(unsigned index, const char *input) {
    oslab_judge_case_begin(3,"trap",ids[index],names[index],"default","main");
    oslab_judge_text("[实验三] 装入公开U片段，借用代码页、用户栈和片段自有结果页。\n");
    for(unsigned n=0;n<512;++n) { code.words[n]=0;stack.words[n]=0;result.words[n]=UINT64_MAX; }
    int64_t bytes=oslab_course_input_copy(input,&code,sizeof code);
    oslab_judge_signed_fact("U片段字节数",bytes);
    if(!oslab_judge_check_u64("input", oslab_judge_label("input"), oslab_judge_expected("input"), bytes>0&&bytes<=4096)) {
        oslab_judge_case_end();return 0;
    }
    const volatile void *pages[]={&code,&stack,&result};
    static const char *checks[]={"map.code","map.stack","map.result"};
    for(unsigned n=0;n<3;++n) {
        /* 本驱动只记自己的借用页是否已映射，允许单个测试用例、整组及再次调用。
         * 已成功映射后不重复要求学生将EEXIST当成功；页始终由课程持有。 */
        int32_t rc=mapped[n]?0:oslab_user_map(0x10000+0x10000*n,physical(pages[n]),4096,n==0?13:11);
        if(rc==-38) { oslab_judge_case_incomplete("UNIMPLEMENTED","借用用户页映射API返回-ENOSYS");return 0; }
        oslab_judge_check_i64(checks[n],"借用页映射返回值",0,rc);
        if(rc) { oslab_judge_case_end();return 0; }
        mapped[n]=1;
    }
    return 1;
}
static int execute(int64_t status) {
    (void)status; /* 各测试用例的预期退出状态由公开目录给出。 */
    struct oslab_user_result end={-999,99};
    int32_t rc=oslab_user_run(0x10000,0x21000,&end);
    if(rc==-38) { oslab_judge_case_incomplete("UNIMPLEMENTED","同步用户执行API返回-ENOSYS");return 0; }
    oslab_judge_check_i64("run.return", oslab_judge_label("run.return"), oslab_judge_expected("run.return"), rc);
    oslab_judge_check_u64("run.reason", oslab_judge_label("run.reason"), oslab_judge_expected("run.reason"), end.reason);
    oslab_judge_check_i64("run.status", oslab_judge_label("run.status"), oslab_judge_expected("run.status"), end.status);
    return 1;
}
void oslab_judge_lab_3_case_trap_registers_testcase(void) {
    if(!prepare(0,"lab3-traps/inputs/registers.bin")||!execute(37))return;
    /* 汇编先装入哨兵，再把ecall后的真实寄存器逐个写进U程序自己的页。
     * 不要求特定TrapFrame；x0硬接零，a0按ABI允许变化，其余均精确比较。 */
    static const char *reg[]={"x0","ra","sp","gp","tp","t0","t1","t2","s0","s1","a0","a1","a2","a3","a4","a5","a6","a7","s2","s3","s4","s5","s6","s7","s8","s9","s10","s11","t3","t4","t5","t6"};
    for(unsigned n=1;n<32;++n) {
        uint64_t expected=n==2?0x20ff0:n==31?0x30000:n==17?0x7fffffff:n==10?(uint64_t)-38:0x1000+n;
        oslab_judge_check_u64(reg[n],"U程序保存的寄存器值",expected,result.words[n]);
    }
    oslab_judge_case_end();
}
void oslab_judge_lab_3_case_trap_sepc_testcase(void) {
    if(!prepare(1,"lab3-traps/inputs/registers.bin")||!execute(37))return;
    oslab_judge_check_i64("next.store", oslab_judge_label("next.store"), oslab_judge_expected("next.store"), (int64_t)result.words[10]);
    oslab_judge_check_u64("next.marker", oslab_judge_label("next.marker"), oslab_judge_expected("next.marker"), result.words[32]);
    oslab_judge_case_end();
}
void oslab_judge_lab_3_case_trap_scause_testcase(void) {
    if(!prepare(2,"lab3-traps/inputs/registers.bin")||!execute(37))return;
    /* scause=8是硬件事实。公开功能检查它被当作U ecall分派，不读取私有CSR快照。 */
    oslab_judge_check_i64("dispatch.unknown", oslab_judge_label("dispatch.unknown"), oslab_judge_expected("dispatch.unknown"), (int64_t)result.words[10]);
    oslab_judge_case_end();
}
static void continuous(unsigned index) {
    if(!prepare(index,"lab3-traps/inputs/continuous.bin")||!execute(0x1234))return;
    static const char *values[]={"call.1","call.2","call.3"};
    static const char *markers[]={"after.1","after.2","after.3"};
    for(unsigned n=0;n<3;++n) {
        oslab_judge_check_i64(values[n],"本次未知调用的真实返回值",-38,(int64_t)result.words[n]);
        oslab_judge_check_u64(markers[n],"本次调用后写入的推进标记",n+1,result.words[4+n]);
    }
    oslab_judge_case_end();
}
void oslab_judge_lab_3_case_trap_bad_syscall_testcase(void) { continuous(3); }
void oslab_judge_lab_3_case_trap_continuous_testcase(void) { continuous(4); }
static uint64_t now(void) { uint64_t t;__asm__ volatile("rdtime %0":"=r"(t));return t; }
static int64_t timer(uint64_t deadline) {
    register uint64_t a0 __asm__("a0")=deadline,a1 __asm__("a1")=0;
    register uint64_t a6 __asm__("a6")=0,a7 __asm__("a7")=0x54494d45;
    __asm__ volatile("ecall":"+r"(a0),"+r"(a1):"r"(a6),"r"(a7):"memory");
    return (int64_t)a0;
}
void oslab_judge_lab_3_case_trap_s_timer_testcase(void) {
    if(!prepare(5,"lab3-traps/inputs/timer.bin"))return;
    /* TIME使用平台10MHz时钟。延后1ms，由U态两千万轮计算越过期限。
     * TIME设置后不再打辅助日志，以免期限在进入U程序前已被消耗。
     * 只观察公开硬件pending/enable与U计算结果，不新增中断计数hook。 */
    oslab_judge_text("[实验三] 使能STIE并设置1ms期限，随后静默执行U态两千万轮计算。\n");
    __asm__ volatile("csrs sie,%0"::"r"((uint64_t)32):"memory");
    uint64_t deadline=now()+10000;
    int64_t armed=timer(deadline);
    int ran=execute(0);
    if(!ran)return;
    oslab_judge_check_i64("timer.arm", oslab_judge_label("timer.arm"), oslab_judge_expected("timer.arm"), armed);
    uint64_t pending,enabled;
    __asm__ volatile("csrr %0,sip":"=r"(pending));
    __asm__ volatile("csrr %0,sie":"=r"(enabled));
    oslab_judge_check_u64("timer.elapsed", oslab_judge_label("timer.elapsed"), oslab_judge_expected("timer.elapsed"), now()>=deadline);
    oslab_judge_check_u64("timer.pending", oslab_judge_label("timer.pending"), oslab_judge_expected("timer.pending"), pending&32);
    oslab_judge_check_u64("timer.enabled", oslab_judge_label("timer.enabled"), oslab_judge_expected("timer.enabled"), enabled&32);
    oslab_judge_check_u64("loop.remaining", oslab_judge_label("loop.remaining"), oslab_judge_expected("loop.remaining"), result.words[0]);
    oslab_judge_check_u64("loop.completed", oslab_judge_label("loop.completed"), oslab_judge_expected("loop.completed"), result.words[1]);
    oslab_judge_check_u64("loop.limit", oslab_judge_label("loop.limit"), oslab_judge_expected("loop.limit"), result.words[2]);
    oslab_judge_check_u64("loop.s0", oslab_judge_label("loop.s0"), oslab_judge_expected("loop.s0"), result.words[3]);
    oslab_judge_check_u64("loop.a1", oslab_judge_label("loop.a1"), oslab_judge_expected("loop.a1"), result.words[4]);
    oslab_judge_case_end();
}
void oslab_judge_lab_3_group_trap_testcase(void) {
    oslab_judge_lab_3_case_trap_registers_testcase();
    oslab_judge_lab_3_case_trap_sepc_testcase();
    oslab_judge_lab_3_case_trap_scause_testcase();
    oslab_judge_lab_3_case_trap_bad_syscall_testcase();
    oslab_judge_lab_3_case_trap_continuous_testcase();
    oslab_judge_lab_3_case_trap_s_timer_testcase();
}
void oslab_judge_lab_3_testcase(void) { oslab_judge_lab_3_group_trap_testcase(); }
