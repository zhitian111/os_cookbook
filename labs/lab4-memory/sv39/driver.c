/* 基础Sv39的公开行为驱动。所有空间、页与复制操作均调用正常功能API。
 * 短U程序只用正常exit ABI并写自己的结果页；课程不读PTE、CSR或TrapFrame，
 * 也不要求学生维护监控对象。每个普通入口完整准备、验证并归还本测试用例资源。 */
#include "../../support/judge/protocol.h"
#include "memory.h"
#include <stddef.h>
extern void oslab_judge_core_services_stop(const char *reason);
#define PAGE UINT64_C(0x20000)
#define OTHER UINT64_C(0x30000)
#define CODE UINT64_C(0x10000)
#define STACK UINT64_C(0x50000)
#define RESULT UINT64_C(0x60000)
#define RW (OSLAB_MEM_READ | OSLAB_MEM_WRITE | OSLAB_MEM_USER)
#define RO (OSLAB_MEM_READ | OSLAB_MEM_USER)
#define RX (OSLAB_MEM_READ | OSLAB_MEM_EXEC | OSLAB_MEM_USER)
#define POOL OSLAB_JUDGE_POOL_PAGES
extern const unsigned char oslab_mem_probe_start[], oslab_mem_probe_end[],
    oslab_mem_read_page[], oslab_mem_read_other[], oslab_mem_read_next[],
    oslab_mem_read_kernel[], oslab_mem_store_page[], oslab_mem_write_page[],
    oslab_mem_execute_page[], oslab_mem_nx_payload[],
    oslab_mem_nx_payload_end[];
static uint64_t held[POOL + 1];
static uint8_t seen[POOL];
static unsigned unimplemented;
/* 只记录本组已实际遇到的错误释放；重启前不能再使用相关空间或测量容量。 */
static const char *ownership_failure;
static const char *ids[] = {"vm.permissions", "vm.isolation", "vm.revoke",
                            "vm.destroy",     "vm.rollback",  "vm.bad-pointer"};
static const char *names[] = {
    0,   0,
    0,  0,
    0, 0};
static int check(const char *id, const char *label, int64_t expected,
                 int64_t actual) {
  if (actual == -38)
    unimplemented = 1;
  return oslab_judge_check_i64(id, label, expected, actual);
}
static void step(const char *message) {
  oslab_judge_text("[Sv39] ");
  oslab_judge_text(message);
  oslab_judge_text("\n");
}
static int map_backing(void *space, uint64_t va, uint64_t flags,
                       uint64_t *mapped) {
  uint64_t pa = 0;
  int32_t status = oslab_page_alloc(&pa);
  if (status)
    return status;
  status = oslab_space_map(space, va, pa, flags);
  if (status)
    oslab_page_free(pa);
  else if (mapped)
    *mapped = pa;
  return status;
}
static int map(void *space, uint64_t va, uint64_t flags) {
  return map_backing(space, va, flags, NULL);
}
static int remap(void *space, uint64_t va, uint64_t flags) {
  uint64_t pa = 0;
  int32_t status = oslab_space_unmap(space, va, &pa);
  if (status)
    return status;
  status = oslab_space_map(space, va, pa, flags);
  if (status)
    oslab_page_free(pa);
  return status;
}
static int prepare(void **space) {
  int32_t status = oslab_space_create(space);
  if (status)
    return status;
  if ((status = map(*space, CODE, RW)) || (status = map(*space, STACK, RW)) ||
      (status = map(*space, RESULT, RW)))
    return status;
  uint64_t size = (uint64_t)(oslab_mem_probe_end - oslab_mem_probe_start);
  if (oslab_space_copy_out(*space, CODE, oslab_mem_probe_start, size) !=
      (int64_t)size)
    return -5;
  if ((status = remap(*space, CODE, RX)))
    return status;
  __asm__ volatile("fence.i" ::: "memory");
  return 0;
}
static int seed(void *space, uint64_t va, unsigned char value, uint64_t flags) {
  int32_t status = map(space, va, RW);
  if (status)
    return status;
  if (oslab_space_copy_out(space, va, &value, 1) != 1)
    return -5;
  return flags == RW ? 0 : remap(space, va, flags);
}
static unsigned retain(uint64_t pa) {
  if (pa < OSLAB_JUDGE_POOL_START || pa >= OSLAB_JUDGE_RAM_END || (pa & 4095))
    return 0;
  unsigned i = (unsigned)((pa - OSLAB_JUDGE_POOL_START) / 4096);
  if (seen[i])
    return 0;
  seen[i] = 1;
  return 1;
}
static int64_t capacity_with_held(unsigned pressure) {
  /* 真实申请至NO_PAGE后归还。持压时保留held前缀，只借未占用尾段记录
   * 本次查询取得的页，避免覆盖压力页清单，也不另占一份大型BSS数组。 */
  if (pressure > POOL)
    return -5;
  for (unsigned i = 0; i < POOL; ++i)
    seen[i] = 0;
  for (unsigned i = 0; i < pressure; ++i)
    if (held[i] && !retain(held[i]))
      return -5;
  unsigned n = pressure;
  int32_t status = 0;
  int bad = 0;
  while (n <= POOL) {
    uint64_t pa = 0;
    status = oslab_page_alloc(&pa);
    if (status)
      break;
    if (!retain(pa)) {
      bad = 1;
      break;
    }
    held[n++] = pa;
  }
  for (unsigned i = pressure; i < n; ++i)
    if (oslab_page_free(held[i]))
      bad = 1;
  return !bad && status == -12 ? (int64_t)(n - pressure)
                             : status ? status : -5;
}
static int64_t capacity(void) { return capacity_with_held(0); }
static int probe_check(const char *tag, const char *suffix, const char *label,
                       int64_t expected, int64_t actual) {
  char id[64];
  unsigned n = 0;
  while (*tag && n < 40)
    id[n++] = *tag++;
  id[n++] = '.';
  while (*suffix && n < 63)
    id[n++] = *suffix++;
  id[n] = 0;
  return check(id, label, expected, actual);
}
static void probe(void *space, const unsigned char *entry, unsigned token,
                  const char *tag, int64_t expected) {
  /* entered/complete/value属于U程序自己的数据。即使一个坏实现直接返回-14，
   * 也不能跳过进入U、执行目标访问或正常exit的必要事实。 */
  struct {
    uint64_t entered, complete, value;
  } result = {0, 0, 0};
  struct oslab_user_result terminal = {-99, 99};
  int seeded =
      probe_check(tag, "seed", "清零本次用户结果页的实际字节数", sizeof(result),
                  oslab_space_copy_out(space, RESULT, &result, sizeof(result)));
  int active = probe_check(tag, "activate", "激活本次空间；同root不额外刷新TLB",
                           0, oslab_space_activate(space));
  int32_t status = -99;
  if (seeded && active)
    status = oslab_space_execute(
        space, CODE + (uint64_t)(entry - oslab_mem_probe_start), STACK + 4096,
        &terminal);
  probe_check(tag, "execute", "正常执行API已真正取得终态并返回S", 0, status);
  probe_check(tag, "reason", "正常exit或同步用户执行错误的终止种类",
              expected < 0 ? 2 : 1, terminal.reason);
  probe_check(tag, "status", "实际用户退出值或执行错误", expected,
              terminal.status);
  probe_check(tag, "copy", "读回用户程序结果页的实际字节数", sizeof(result),
              oslab_space_copy_in(space, &result, RESULT, sizeof(result)));
  probe_check(tag, "entered", "用户代码已经执行到目标访问之前", token,
              result.entered);
  probe_check(tag, "complete", "合法访问到达结束；非法访问未越过故障指令",
              expected < 0 ? 0 : 1, result.complete);
  probe_check(tag, "value", "用户代码实际读回的数据",
              expected < 0 ? 0 : expected, result.value);
}
static uint64_t word(const unsigned char *v) {
  return (uint64_t)v[0] | ((uint64_t)v[1] << 8) | ((uint64_t)v[2] << 16) |
         ((uint64_t)v[3] << 24);
}
static void run_case(unsigned index) {
  unimplemented = 0;
  oslab_judge_case_begin(4, "sv39", ids[index], names[index], "default",
                         "main");
  if (ownership_failure) {
    oslab_judge_case_incomplete("PREREQUISITE", ownership_failure);
    return;
  }
  void *a = NULL, *b = NULL;
  struct oslab_mapping qa = {0}, qb = {0};
  int64_t baseline = -1;
  step("先建立并销毁临时空间，完成共享S映射初始化；随后实测本测试用例容量基线。");
  if (!check("fixture.create", oslab_judge_label("fixture.create"), oslab_judge_expected("fixture.create"), oslab_space_create(&a)))
    goto finish;
  if (!check("fixture.destroy", oslab_judge_label("fixture.destroy"), oslab_judge_expected("fixture.destroy"), oslab_space_destroy(a)))
    goto finish;
  a = NULL;
  baseline = capacity();
  check("capacity.positive", oslab_judge_label("capacity.positive"), oslab_judge_expected("capacity.positive"), baseline > 0);
  if (baseline <= 0)
    goto finish;
  if (!check("fixture.prepare", oslab_judge_label("fixture.prepare"), oslab_judge_expected("fixture.prepare"), prepare(&a)))
    goto finish;
  if (index == 0) {
    step("先真实U写入并读回0x42，再改为RO；写入必须终止且原字节保持。随后准备有"
         "效NX机器码。");
    check("ro.seed", oslab_judge_label("ro.seed"), oslab_judge_expected("ro.seed"), seed(a, PAGE, 0x41, RW));
    probe(a, oslab_mem_write_page, 7, "write", 0x42);
    check("ro.remap", oslab_judge_label("ro.remap"), oslab_judge_expected("ro.remap"), remap(a, PAGE, RO));
    check("ro.lookup", oslab_judge_label("ro.lookup"), oslab_judge_expected("ro.lookup"), oslab_space_lookup(a, PAGE + 7, &qa));
    check("ro.offset", oslab_judge_label("ro.offset"), oslab_judge_expected("ro.offset"), qa.physical & 4095);
    check("ro.flags", oslab_judge_label("ro.flags"), oslab_judge_expected("ro.flags"), qa.permissions);
    check("ro.size", oslab_judge_label("ro.size"), oslab_judge_expected("ro.size"), qa.page_bytes);
    probe(a, oslab_mem_read_page, 1, "read", 0x42);
    probe(a, oslab_mem_store_page, 5, "store", -14);
    unsigned char byte = 0;
    check("ro.copy", oslab_judge_label("ro.copy"), oslab_judge_expected("ro.copy"), oslab_space_copy_in(a, &byte, PAGE, 1));
    check("ro.unchanged", oslab_judge_label("ro.unchanged"), oslab_judge_expected("ro.unchanged"), byte);
    check("nx.writable", oslab_judge_label("nx.writable"), oslab_judge_expected("nx.writable"), remap(a, PAGE, RW));
    uint64_t length =
        (uint64_t)(oslab_mem_nx_payload_end - oslab_mem_nx_payload);
    check("nx.copy", oslab_judge_label("nx.copy"), length, oslab_space_copy_out(a, PAGE, oslab_mem_nx_payload, length));
    check("nx.readonly", oslab_judge_label("nx.readonly"), oslab_judge_expected("nx.readonly"), remap(a, PAGE, RO));
    __asm__ volatile("fence.i" ::: "memory");
    probe(a, oslab_mem_execute_page, 6, "execute", -14);
  } else if (index == 1) {
    step("同时持有A/B的不同backing，同一VA分别读0x41/"
         "0x42；非法peer与S-only访问必须终止。");
    if (!check("b.prepare", oslab_judge_label("b.prepare"), oslab_judge_expected("b.prepare"), prepare(&b)))
      goto finish;
    check("a.seed", oslab_judge_label("a.seed"), oslab_judge_expected("a.seed"), seed(a, PAGE, 0x41, RW));
    check("b.seed", oslab_judge_label("b.seed"), oslab_judge_expected("b.seed"), seed(b, PAGE, 0x42, RW));
    check("peer.map", oslab_judge_label("peer.map"), oslab_judge_expected("peer.map"), seed(a, OTHER, 0x41, RW));
    check("a.lookup", oslab_judge_label("a.lookup"), oslab_judge_expected("a.lookup"), oslab_space_lookup(a, PAGE, &qa));
    check("b.lookup", oslab_judge_label("b.lookup"), oslab_judge_expected("b.lookup"), oslab_space_lookup(b, PAGE, &qb));
    check("backing.distinct", oslab_judge_label("backing.distinct"), oslab_judge_expected("backing.distinct"), qa.physical != qb.physical);
    probe(a, oslab_mem_read_page, 1, "a.read", 0x41);
    probe(b, oslab_mem_read_page, 1, "b.read", 0x42);
    probe(b, oslab_mem_read_other, 2, "peer", -14);
    probe(a, oslab_mem_read_kernel, 4, "kernel", -14);
  } else if (index == 2) {
    step("映射并写入0x41后，先检查backing已交给空间、调用者不能直接释放；"
         "随后再预热翻译、撤销并重映为0x42。");
    /* 保留本测试用例自己申请的PA，不从学生私有页表或所有权结构取值。 */
    uint64_t backing = 0;
    int32_t seeded = map_backing(a, PAGE, RW, &backing);
    unsigned char byte = 0x41;
    if (!seeded && oslab_space_copy_out(a, PAGE, &byte, 1) != 1)
      seeded = -5;
    if (!check("old.seed", oslab_judge_label("old.seed"), oslab_judge_expected("old.seed"), seeded))
      goto finish;
    int32_t freed = oslab_page_free(backing);
    oslab_judge_signed_fact("已映射backing的page_free实际返回", freed);
    if (!check("mapped.free.refused", oslab_judge_label("mapped.free.refused"), oslab_judge_expected("mapped.free.refused"), freed < 0)) {
      /* 非负值表示页已被释放或返回值错误，不能继续访问、撤销或重复归还它。 */
      ownership_failure = "已映射backing未拒绝外部释放，后续Sv39测试前置失效";
      oslab_judge_core_services_stop(ownership_failure);
      step("已记录释放错误；只切回启动空间并返回，不再使用该映射或遍历页容量。");
      check("cleanup.deactivate", oslab_judge_label("cleanup.deactivate"), oslab_judge_expected("cleanup.deactivate"), oslab_space_activate(NULL));
      oslab_judge_case_end();
      return;
    }
    /* 所有权观察在热读之前结束；保留下面热读到unmap之间的原调用链。 */
    probe(a, oslab_mem_read_page, 1, "warm", 0x41);
    uint64_t old = 0;
    check("old.unmap", oslab_judge_label("old.unmap"), oslab_judge_expected("old.unmap"), oslab_space_unmap(a, PAGE, &old));
    check("old.absent", oslab_judge_label("old.absent"), oslab_judge_expected("old.absent"), oslab_space_lookup(a, PAGE, &qa));
    probe(a, oslab_mem_read_page, 1, "revoked", -14);
    check("old.free", oslab_judge_label("old.free"), oslab_judge_expected("old.free"), old ? oslab_page_free(old) : -5);
    check("new.seed", oslab_judge_label("new.seed"), oslab_judge_expected("new.seed"), seed(a, PAGE, 0x42, RW));
    probe(a, oslab_mem_read_page, 1, "remapped", 0x42);
  } else if (index == 3) {
    step(
        "真实访问后切离并销毁A，耗尽分配验证全部自有资源归还；新B不继承旧VA。");
    check("old.seed", oslab_judge_label("old.seed"), oslab_judge_expected("old.seed"), seed(a, PAGE, 0x41, RW));
    probe(a, oslab_mem_read_page, 1, "old.read", 0x41);
    check("old.deactivate", oslab_judge_label("old.deactivate"), oslab_judge_expected("old.deactivate"), oslab_space_activate(NULL));
    if (!check("old.destroy", oslab_judge_label("old.destroy"), oslab_judge_expected("old.destroy"), oslab_space_destroy(a)))
      goto finish;
    a = NULL;
    check("destroy.capacity", oslab_judge_label("destroy.capacity"), baseline, capacity());
    if (!check("b.prepare", oslab_judge_label("b.prepare"), oslab_judge_expected("b.prepare"), prepare(&b)))
      goto finish;
    check("b.absent", oslab_judge_label("b.absent"), oslab_judge_expected("b.absent"), oslab_space_lookup(b, PAGE, &qb));
    probe(b, oslab_mem_read_page, 1, "new.read", -14);
  } else if (index == 4) {
    step("保留旧映射，实际持有压力页至NO_"
         "PAGE后仅放回一页；两页事务必须完整回滚。");
    check("old.seed", oslab_judge_label("old.seed"), oslab_judge_expected("old.seed"), seed(a, PAGE, 0x41, RW));
    for (unsigned i = 0; i < POOL; ++i)
      seen[i] = 0;
    unsigned n = 0;
    int32_t terminal = 0;
    while (n <= POOL) {
      uint64_t pa = 0;
      terminal = oslab_page_alloc(&pa);
      if (terminal)
        break;
      if (!retain(pa)) {
        terminal = -5;
        break;
      }
      held[n++] = pa;
    }
    check("pressure.errno", oslab_judge_label("pressure.errno"), oslab_judge_expected("pressure.errno"), terminal);
    check("pressure.count", oslab_judge_label("pressure.count"), oslab_judge_expected("pressure.count"), n > 0);
    if (terminal == -12 && n) {
      unsigned middle = n / 2;
      int32_t freed = oslab_page_free(held[middle]);
      check("pressure.free", oslab_judge_label("pressure.free"), oslab_judge_expected("pressure.free"), freed);
      if (!freed)
        held[middle] = 0;
      uint64_t one = 0, extra = 0;
      int32_t got = oslab_page_alloc(&one);
      check("before.one", oslab_judge_label("before.one"), oslab_judge_expected("before.one"), got);
      int32_t more = oslab_page_alloc(&extra);
      check("before.terminal", oslab_judge_label("before.terminal"), oslab_judge_expected("before.terminal"), more);
      check("before.restore", oslab_judge_label("before.restore"), oslab_judge_expected("before.restore"), !got ? oslab_page_free(one) : -5);
      if (!more)
        oslab_page_free(extra);
      check("transaction.errno", oslab_judge_label("transaction.errno"), oslab_judge_expected("transaction.errno"), oslab_space_map_zeroed_range(a, OTHER, 2, RW));
      check("first.absent", oslab_judge_label("first.absent"), oslab_judge_expected("first.absent"), oslab_space_lookup(a, OTHER, &qa));
      check("second.absent", oslab_judge_label("second.absent"), oslab_judge_expected("second.absent"), oslab_space_lookup(a, OTHER + 4096, &qb));
      got = oslab_page_alloc(&one);
      check("after.one", oslab_judge_label("after.one"), oslab_judge_expected("after.one"), got);
      more = oslab_page_alloc(&extra);
      check("after.terminal", oslab_judge_label("after.terminal"), oslab_judge_expected("after.terminal"), more);
      check("after.restore", oslab_judge_label("after.restore"), oslab_judge_expected("after.restore"), !got ? oslab_page_free(one) : -5);
      if (!more)
        oslab_page_free(extra);
    }
    unsigned released = 0, owned = 0;
    for (unsigned i = 0; i < n; ++i)
      if (held[i]) {
        ++owned;
        if (!oslab_page_free(held[i]))
          ++released;
      }
    check("pressure.cleanup", oslab_judge_label("pressure.cleanup"), owned, released);

    step("保留旧空间和数据，再检查0x40000000开始的四个新用户页。"
         "本次不预先映射该路径，允许实现已有空页表；只按正常API判断回滚。");
    const uint64_t fresh = UINT64_C(0x40000000);
    static const char *before_absent[] = {
        "new.before.absent.1", "new.before.absent.2",
        "new.before.absent.3", "new.before.absent.4"};
    static const char *after_absent[] = {
        "new.after.absent.1", "new.after.absent.2",
        "new.after.absent.3", "new.after.absent.4"};
    for (unsigned i = 0; i < 4; ++i)
      check(before_absent[i], oslab_judge_label(before_absent[i]),
            oslab_judge_expected(before_absent[i]),
            oslab_space_lookup(a, fresh + (uint64_t)i * 4096, &qa));
    struct oslab_mapping old_before = {0}, old_after = {0};
    check("new.old.lookup", oslab_judge_label("new.old.lookup"),
          oslab_judge_expected("new.old.lookup"),
          oslab_space_lookup(a, PAGE, &old_before));
    for (unsigned i = 0; i < POOL; ++i)
      seen[i] = 0;
    n = 0;
    terminal = 0;
    while (n <= POOL) {
      uint64_t pa = 0;
      terminal = oslab_page_alloc(&pa);
      if (terminal)
        break;
      if (!retain(pa)) {
        terminal = -5;
        break;
      }
      held[n++] = pa;
    }
    check("new.pressure.errno", oslab_judge_label("new.pressure.errno"),
          oslab_judge_expected("new.pressure.errno"), terminal);
    check("new.pressure.count", oslab_judge_label("new.pressure.count"),
          oslab_judge_expected("new.pressure.count"), n >= 3);
    if (terminal == -12 && n >= 3) {
      released = 0;
      for (unsigned i = 0; i < 3; ++i) {
        int32_t status = oslab_page_free(held[i]);
        oslab_judge_signed_fact("释放新路径压力页的实际返回", status);
        if (!status) {
          held[i] = 0;
          ++released;
        }
      }
      check("new.pressure.free", oslab_judge_label("new.pressure.free"),
            oslab_judge_expected("new.pressure.free"), released);
      int64_t before = capacity_with_held(n);
      oslab_judge_signed_fact("新路径事务前实际可分配页数", before);
      check("new.before.capacity", oslab_judge_label("new.before.capacity"),
            oslab_judge_expected("new.before.capacity"), before);
      step("实际只余三页，申请四个数据页；即使页表已预建，也不能完整提交。"
           "返回后先核库存，再检查旧映射和新leaf，最后才销毁空间。");
      oslab_judge_fact("新路径起始用户VA", fresh);
      int32_t status = oslab_space_map_zeroed_range(a, fresh, 4, RW);
      oslab_judge_signed_fact("新路径范围映射的实际返回", status);
      check("new.transaction.errno", oslab_judge_label("new.transaction.errno"),
            oslab_judge_expected("new.transaction.errno"), status);
      int64_t after = capacity_with_held(n);
      oslab_judge_signed_fact("新路径事务后实际可分配页数", after);
      /* 合法预建空表可能随回滚一并回收；库存增加不表示错误，不能要求固定表数。 */
      check("new.after.capacity", oslab_judge_label("new.after.capacity"),
            oslab_judge_expected("new.after.capacity"),
            before >= 0 && after >= before);
      for (unsigned i = 0; i < 4; ++i)
        check(after_absent[i], oslab_judge_label(after_absent[i]),
              oslab_judge_expected(after_absent[i]),
              oslab_space_lookup(a, fresh + (uint64_t)i * 4096, &qa));
      check("new.old.after.lookup", oslab_judge_label("new.old.after.lookup"),
            oslab_judge_expected("new.old.after.lookup"),
            oslab_space_lookup(a, PAGE, &old_after));
      check("new.old.physical", oslab_judge_label("new.old.physical"),
            (int64_t)old_before.physical, (int64_t)old_after.physical);
      check("new.old.permissions", oslab_judge_label("new.old.permissions"),
            (int64_t)old_before.permissions, (int64_t)old_after.permissions);
      check("new.old.page-bytes", oslab_judge_label("new.old.page-bytes"),
            (int64_t)old_before.page_bytes, (int64_t)old_after.page_bytes);
    }
    released = owned = 0;
    for (unsigned i = 0; i < n; ++i)
      if (held[i]) {
        ++owned;
        if (!oslab_page_free(held[i]))
          ++released;
      }
    check("new.pressure.cleanup", oslab_judge_label("new.pressure.cleanup"),
          owned, released);
    step("新路径压力页已归还；继续真实U访问旧数据和原来的两个缺页地址。");
    probe(a, oslab_mem_read_page, 1, "old.read", 0x41);
    probe(a, oslab_mem_read_other, 2, "first.read", -14);
    probe(a, oslab_mem_read_next, 3, "second.read", -14);
  } else {
    step("选取非相邻物理backing做跨页复制；缺页/只读/溢出/"
         "他空间指针在副作用前拒绝。");
    uint64_t pages[3] = {0};
    unsigned count = 0;
    while (count < 3 && oslab_page_alloc(&pages[count]) == 0)
      ++count;
    check("copy.allocated", oslab_judge_label("copy.allocated"), oslab_judge_expected("copy.allocated"), count);
    if (count != 3) {
      for (unsigned i = 0; i < count; ++i)
        oslab_page_free(pages[i]);
      goto finish;
    }
    for (unsigned i = 0; i < 3; ++i)
      for (unsigned j = i + 1; j < 3; ++j)
        if (pages[i] > pages[j]) {
          uint64_t tmp = pages[i];
          pages[i] = pages[j];
          pages[j] = tmp;
        }
    check("copy.nonadjacent", oslab_judge_label("copy.nonadjacent"), oslab_judge_expected("copy.nonadjacent"), pages[2] - pages[0] > 4096);
    int32_t first = oslab_space_map(a, PAGE, pages[0], RW);
    int32_t second = oslab_space_map(a, PAGE + 4096, pages[2], RW);
    check("copy.first", oslab_judge_label("copy.first"), oslab_judge_expected("copy.first"), first);
    check("copy.second", oslab_judge_label("copy.second"), oslab_judge_expected("copy.second"), second);
    if (first)
      oslab_page_free(pages[0]);
    if (second)
      oslab_page_free(pages[2]);
    check("copy.spare", oslab_judge_label("copy.spare"), oslab_judge_expected("copy.spare"), oslab_page_free(pages[1]));
    const unsigned char bytes[4] = {0x41, 0x42, 0x43, 0x44};
    unsigned char dst[4] = {0xcc, 0xcc, 0xcc, 0xcc};
    check("copy.out", oslab_judge_label("copy.out"), oslab_judge_expected("copy.out"), oslab_space_copy_out(a, PAGE + 4094, bytes, 4));
    check("copy.in", oslab_judge_label("copy.in"), oslab_judge_expected("copy.in"), oslab_space_copy_in(a, dst, PAGE + 4094, 4));
    check("copy.bytes", oslab_judge_label("copy.bytes"), oslab_judge_expected("copy.bytes"), word(dst));
    check("missing.seed", oslab_judge_label("missing.seed"), oslab_judge_expected("missing.seed"), seed(a, OTHER, 0x77, RW));
    for (unsigned i = 0; i < 4; ++i)
      dst[i] = 0xcc;
    check("missing.errno", oslab_judge_label("missing.errno"), oslab_judge_expected("missing.errno"), oslab_space_copy_in(a, dst, OTHER + 4094, 4));
    check("missing.unchanged", oslab_judge_label("missing.unchanged"), oslab_judge_expected("missing.unchanged"), word(dst));
    check("readonly.seed", oslab_judge_label("readonly.seed"), oslab_judge_expected("readonly.seed"), oslab_space_copy_out(a, PAGE, bytes, 4));
    check("readonly.remap", oslab_judge_label("readonly.remap"), oslab_judge_expected("readonly.remap"), remap(a, PAGE, RO));
    check("readonly.errno", oslab_judge_label("readonly.errno"), oslab_judge_expected("readonly.errno"), oslab_space_copy_out(a, PAGE, "xxxx", 4));
    check("readonly.copy", oslab_judge_label("readonly.copy"), oslab_judge_expected("readonly.copy"), oslab_space_copy_in(a, dst, PAGE, 4));
    check("readonly.unchanged", oslab_judge_label("readonly.unchanged"), oslab_judge_expected("readonly.unchanged"), word(dst));
    for (unsigned i = 0; i < 4; ++i)
      dst[i] = 0xcc;
    check("overflow.errno", oslab_judge_label("overflow.errno"), oslab_judge_expected("overflow.errno"), oslab_space_copy_in(a, dst, UINT64_MAX - 1, 4));
    check("overflow.unchanged", oslab_judge_label("overflow.unchanged"), oslab_judge_expected("overflow.unchanged"), word(dst));
    check("peer.create", oslab_judge_label("peer.create"), oslab_judge_expected("peer.create"), oslab_space_create(&b));
    check("peer.errno", oslab_judge_label("peer.errno"), oslab_judge_expected("peer.errno"), oslab_space_copy_in(b, dst, PAGE, 4));
    check("peer.unchanged", oslab_judge_label("peer.unchanged"), oslab_judge_expected("peer.unchanged"), word(dst));
  }
finish:
  step("切回启动空间，销毁本测试用例拥有空间；最后再次真实耗尽分配并归还，核对容量恢"
       "复。");
  check("cleanup.deactivate", oslab_judge_label("cleanup.deactivate"), oslab_judge_expected("cleanup.deactivate"), oslab_space_activate(NULL));
  check("cleanup.a", oslab_judge_label("cleanup.a"), oslab_judge_expected("cleanup.a"), a ? oslab_space_destroy(a) : 0);
  check("cleanup.b", oslab_judge_label("cleanup.b"), oslab_judge_expected("cleanup.b"), b ? oslab_space_destroy(b) : 0);
  check("cleanup.capacity", oslab_judge_label("cleanup.capacity"), baseline, capacity());
  if (unimplemented)
    oslab_judge_case_incomplete("UNIMPLEMENTED", "正常内存功能API实际返回-38");
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_4_group_sv39_testcase(void) {
  for (unsigned i = 0; i < 6; ++i)
    run_case(i);
}
void oslab_sv39_course_run(void) { oslab_judge_lab_4_group_sv39_testcase(); }
#define MEMORY_CASE(slug, index)                                               \
  void oslab_judge_lab_4_case_##slug##_testcase(void) { run_case(index); }
MEMORY_CASE(vm_permissions, 0)
MEMORY_CASE(vm_isolation, 1)
MEMORY_CASE(vm_revoke, 2)
MEMORY_CASE(vm_destroy, 3)
MEMORY_CASE(vm_rollback, 4)
MEMORY_CASE(vm_bad_pointer, 5)

/* 后期ABI入口：需要正常ELF任务、调度与前台stdin，基础Sv39组不隐含调用。
 * 借用task的真实地址空间到join为止；只按正常map/unmap约定转移页所有权。 */
int32_t oslab_task_create(const unsigned char *elf, uint64_t bytes,
                          uint64_t *id);
int32_t oslab_task_address_space(uint64_t id, void **space);
int32_t oslab_task_set_stdin_owner(uint64_t id);
int32_t oslab_task_run(void);
int32_t oslab_task_join(uint64_t id, int32_t *status, uint32_t *reason);
extern const unsigned char oslab_sv39_sv39_abi_c_start[],
    oslab_sv39_sv39_abi_c_end[], oslab_sv39_sv39_abi_rust_start[],
    oslab_sv39_sv39_abi_rust_end[];
static unsigned char abi_page[4096];
static void run_abi(unsigned rust) {
  unimplemented = 0;
  oslab_judge_case_begin(4, "sv39", "vm.bad-pointer", names[5],
                         rust ? "Rust" : "C", "abi");
  if (ownership_failure) {
    oslab_judge_case_incomplete("PREREQUISITE", ownership_failure);
    return;
  }
  step("ABI前置为正常ELF任务、调度和stdin；本测试用例运行真实read/write，不以copy "
       "API冒充系统调用。");
  void *warm = NULL, *space = NULL, *peer = NULL;
  uint64_t task = 0;
  int64_t baseline = -1;
  if (!check("abi.warm.create", oslab_judge_label("abi.warm.create"), oslab_judge_expected("abi.warm.create"), oslab_space_create(&warm)))
    goto cleanup;
  if (!check("abi.warm.destroy", oslab_judge_label("abi.warm.destroy"), oslab_judge_expected("abi.warm.destroy"), oslab_space_destroy(warm)))
    goto cleanup;
  warm = NULL;
  baseline = capacity();
  check("abi.baseline", oslab_judge_label("abi.baseline"), oslab_judge_expected("abi.baseline"), baseline > 0);
  const unsigned char *elf =
      rust ? oslab_sv39_sv39_abi_rust_start : oslab_sv39_sv39_abi_c_start;
  const unsigned char *end =
      rust ? oslab_sv39_sv39_abi_rust_end : oslab_sv39_sv39_abi_c_end;
  if (!check("abi.create", oslab_judge_label("abi.create"), oslab_judge_expected("abi.create"), oslab_task_create(elf, end - elf, &task)))
    goto cleanup;
  if (!check("abi.borrow", oslab_judge_label("abi.borrow"), oslab_judge_expected("abi.borrow"), oslab_task_address_space(task, &space)))
    goto execute;
  struct oslab_mapping first = {0};
  check("abi.lookup", oslab_judge_label("abi.lookup"), oslab_judge_expected("abi.lookup"), oslab_space_lookup(space, PAGE, &first));
  check("abi.backup", oslab_judge_label("abi.backup"), oslab_judge_expected("abi.backup"), oslab_space_copy_in(space, abi_page, PAGE + 4096, 4096));
  /* 同时取得三个候选页，必可从合法唯一页里选到与第一页非相邻的一页。
   * 不假定分配器按地址顺序返回，不把学生内部算法作为前置。 */
  uint64_t candidates[3] = {0}, replacement = 0;
  unsigned n = 0;
  while (n < 3 && oslab_page_alloc(&candidates[n]) == 0)
    ++n;
  check("abi.candidates", oslab_judge_label("abi.candidates"), oslab_judge_expected("abi.candidates"), n);
  for (unsigned i = 0; i < n; ++i) {
    uint64_t delta = candidates[i] > first.physical
                         ? candidates[i] - first.physical
                         : first.physical - candidates[i];
    if (!replacement && delta > 4096) {
      replacement = candidates[i];
      candidates[i] = 0;
    }
  }
  unsigned released = 0, owned = 0;
  for (unsigned i = 0; i < n; ++i)
    if (candidates[i]) {
      ++owned;
      if (!oslab_page_free(candidates[i]))
        ++released;
    }
  check("abi.spare.free", oslab_judge_label("abi.spare.free"), owned, released);
  check("abi.nonadjacent", oslab_judge_label("abi.nonadjacent"), oslab_judge_expected("abi.nonadjacent"), replacement != 0);
  if (replacement) {
    uint64_t old = 0;
    int32_t removed = oslab_space_unmap(space, PAGE + 4096, &old);
    check("abi.unmap", oslab_judge_label("abi.unmap"), oslab_judge_expected("abi.unmap"), removed);
    int32_t mapped =
        removed ? -5 : oslab_space_map(space, PAGE + 4096, replacement, RW);
    check("abi.map", oslab_judge_label("abi.map"), oslab_judge_expected("abi.map"), mapped);
    if (mapped)
      oslab_page_free(replacement);
    check("abi.old.free", oslab_judge_label("abi.old.free"), oslab_judge_expected("abi.old.free"), !removed ? oslab_page_free(old) : -5);
    check("abi.restore", oslab_judge_label("abi.restore"), oslab_judge_expected("abi.restore"), oslab_space_copy_out(space, PAGE + 4096, abi_page, 4096));
  }
  check("abi.peer.create", oslab_judge_label("abi.peer.create"), oslab_judge_expected("abi.peer.create"), oslab_space_create(&peer));
  check("abi.peer.map", oslab_judge_label("abi.peer.map"), oslab_judge_expected("abi.peer.map"), seed(peer, OTHER, 0x77, RW));
  check("abi.missing.map", oslab_judge_label("abi.missing.map"), oslab_judge_expected("abi.missing.map"), map(space, UINT64_C(0x40000), RW));
  check("abi.missing.seed", oslab_judge_label("abi.missing.seed"), oslab_judge_expected("abi.missing.seed"), oslab_space_copy_out(space, UINT64_C(0x40ffe), "XY", 2));
  check("abi.readonly", oslab_judge_label("abi.readonly"), oslab_judge_expected("abi.readonly"), remap(space, PAGE, RO));
execute:
  check("abi.stdin", oslab_judge_label("abi.stdin"), oslab_judge_expected("abi.stdin"), oslab_task_set_stdin_owner(task));
  /* 公共run与judge响应相同输入事件。机器input记录在输出窗口之前，
   * 窗口期间只有真实用户write；宿主独立核对完整ABCD及无错误路径额外输出。 */
  const unsigned char input[] = {'P', 'Q'};
  oslab_judge_text("[Sv39 ABI] 开始真实read/write与错误指针检查；调度至任务终态，输出窗口内预期仅ABCD。\n");
  oslab_judge_input_uart(input, sizeof(input));
  oslab_judge_output_begin();
  int32_t ran = oslab_task_run();
  oslab_judge_output_end();
  check("abi.run", oslab_judge_label("abi.run"), oslab_judge_expected("abi.run"), ran);
  int64_t result[12] = {0};
  check("abi.result.copy", oslab_judge_label("abi.result.copy"), sizeof(result), space ? oslab_space_copy_in(space, result, UINT64_C(0x21020),
                                    sizeof(result))
              : -5);
  const int64_t expected_result[] = {0x53563339, 1,   'P',  4, -14, -14,
                                     -75,        -14, 0x55, 1, 'Q', 1};
  const char *checks[] = {
      "abi.entered",        "abi.handshake.read", "abi.handshake.byte",
      "abi.cross.write",    "abi.missing.write",  "abi.readonly.read",
      "abi.overflow.write", "abi.peer.write",     "abi.canary",
      "abi.final.read",     "abi.final.byte",     "abi.completed"};
  const char *labels[] = {"用户代码已开始执行",
                          "合法read先读取一个握手字节",
                          "握手实际取得P",
                          "跨非相邻物理页write返回4",
                          "缺页范围write返回EFAULT",
                          "RO目标read返回EFAULT",
                          "溢出范围write返回EOVERFLOW",
                          "本空间未映射peer指针write返回EFAULT",
                          "非法操作后0x55哨兵未改变",
                          "后续合法read实际取得一个字节",
                          "非法read没有消费排队Q",
                          "全部用户ABI步骤已完成"};
  for (unsigned i = 0; i < 12; ++i)
    check(checks[i], labels[i], expected_result[i], result[i]);
cleanup:
  if (task) {
    int32_t status = -99;
    uint32_t reason = 99;
    oslab_judge_text("[Sv39 ABI] 开始join用户任务，等待终态并回收真实资源。\n");
    check("abi.join", oslab_judge_label("abi.join"), oslab_judge_expected("abi.join"), oslab_task_join(task, &status, &reason));
    check("abi.exit.status", oslab_judge_label("abi.exit.status"), oslab_judge_expected("abi.exit.status"), status);
    check("abi.exit.reason", oslab_judge_label("abi.exit.reason"), oslab_judge_expected("abi.exit.reason"), reason);
  }
  check("abi.stdin.release", oslab_judge_label("abi.stdin.release"), oslab_judge_expected("abi.stdin.release"), oslab_task_set_stdin_owner(0));
  if (warm)
    check("abi.warm.cleanup", oslab_judge_label("abi.warm.cleanup"), oslab_judge_expected("abi.warm.cleanup"), oslab_space_destroy(warm));
  check("abi.peer.destroy", oslab_judge_label("abi.peer.destroy"), oslab_judge_expected("abi.peer.destroy"), peer ? oslab_space_destroy(peer) : 0);
  check("abi.capacity", oslab_judge_label("abi.capacity"), baseline, capacity());
  if (unimplemented)
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "正常任务或内存API实际返回-38");
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_4_case_vm_bad_pointer_abi_testcase(void) {
  run_abi(0);
  run_abi(1);
}
void oslab_judge_lab_4_group_sv39_abi_testcase(void) {
  oslab_judge_lab_4_case_vm_bad_pointer_abi_testcase();
}
