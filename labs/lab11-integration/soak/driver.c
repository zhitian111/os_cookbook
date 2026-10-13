/* 同一生产shell中的真实耗尽→8owner×256child→缺项恢复。课程拥有的U程序
 * 核对完整MQ记录并保存实际ID；S只调用正常功能与复制这些普通用户数据。
 * 无私有任务表/TrapFrame/资源observer，宿主筛选也不决定执行。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "../common/capacity.h"
#include "../common/shell-result.h"
#include "scenario.h"
#define ROUNDS 500000u
struct session {
  int32_t error, run, copy, join, status, unmount, clear, pressure, release;
  uint32_t reason;
  unsigned mode, held, owners[2], records[2], ids[2], destroyed[2],
      completed[2];
  int64_t global_pages, final_pages, before_pages, after_pages, before_queues,
      after_queues, before_tasks, after_tasks;
  struct shell_result shell;
};
static const char *ids[] = {"soak.exhaustion-rollback-and-recovery",
                            "soak.repeated-c", "soak.repeated-rust",
                            "soak.missing-entry-recovery",
                            "soak.same-run-resource-baseline"};
static const char *names[] = {0,
                              0, 0,
                              0,
                              0};
static unsigned length(const char *s) {
  unsigned n = 0;
  while (s[n])
    n++;
  return n;
}
static int name_is(const struct shell_event *e, const char *name) {
  unsigned n = length(name);
  if (e->name_length != n)
    return 0;
  for (unsigned i = 0; i < n; i++)
    if (e->name[i] != name[i])
      return 0;
  return 1;
}
static int complete(const struct shell_event *e, uint64_t child,
                    int32_t status) {
  struct oslab_mq_record r;
  for (unsigned i = 0; i < 96; i++)
    ((unsigned char *)&r)[i] = e->message[i];
  if (e->kind != 2 || e->returned || r.kind != 2 || r.source_task_id != child ||
      r.completion_status != status || r.completion_reason != 1 ||
      r.payload_length || r.reserved_zero)
    return 0;
  for (unsigned i = 0; i < 64; i++)
    if (r.payload[i])
      return 0;
  return 1;
}
/* 测的是实际还能创建多少普通任务。逐个join目标，不能用run全部结束去等
 * 正在读下一命令的shell；失败创建和每个probe退出都走真实正常回收。 */
static int64_t task_capacity(const uint8_t *elf, uint64_t bytes) {
  /* 不固定学生任务表大小。逐个普通创建，直到真实资源限制返回；暂存ID
   * 来自已有16MiB内核heap，所有成功probe都由正常join安全回收。 */
  uint64_t *tasks = oslab_heap_alloc(OSLAB_JUDGE_POOL_PAGES * sizeof(*tasks), 16);
  if (!tasks)
    return -12;
  unsigned count = 0;
  int32_t rc = 0;
  int bad = 0;
  while (count < OSLAB_JUDGE_POOL_PAGES) {
    uint64_t id = 0;
    rc = oslab_task_create(elf, bytes, &id);
    if (rc) {
      if (id)
        bad = 1;
      break;
    }
    if (!id)
      bad = 1;
    for (unsigned i = 0; i < count; i++)
      if (tasks[i] == id)
        bad = 1;
    tasks[count++] = id;
  }
  int limit = count == OSLAB_JUDGE_POOL_PAGES; /* 不能把未实际抵达限制的计数当完整容量。 */
  for (unsigned i = 0; i < count; i++) {
    int32_t status = -99;
    uint32_t reason = 99;
    if (oslab_task_join(tasks[i], &status, &reason) || status || reason != 1)
      bad = 1;
  }
  oslab_heap_free(tasks);
  if (bad)
    return -5;
  if (limit)
    return -75;
  return rc == -11 || rc == -12 ? (int64_t)count : rc;
}
static int read_shell(void *space, struct session *s) {
  s->copy = (int32_t)oslab_space_copy_in(space, &s->shell, SHELL_RESULT_VA,
                                         sizeof s->shell);
  return s->copy == (int32_t)sizeof s->shell;
}
/* owner完成后正常yield一次，使这份U自有结果仍在正常地址空间内可读。
 * 没有按内核现场推测已经reap；其真实退出另由shell的完整完成消息证明。 */
static void save_owner(struct session *s, unsigned lang, unsigned run,
                       const uint64_t *w) {
  int valid = w[0] == UINT64_C(0x4f534c534f414b31) && w[1] == 1 &&
              w[2] == lang && w[3] == run && w[4] == 1 && w[5] <= 256 &&
              w[6] == 1;
  unsigned unique = 0;
  for (unsigned i = 0; i < w[5] && i < 256; i++) {
    int seen = w[8 + i] == 0;
    for (unsigned j = 0; j < i; j++)
      if (w[8 + j] == w[8 + i])
        seen = 1;
    if (!seen)
      unique++;
  }
  s->owners[lang]++;
  s->records[lang] += valid ? (unsigned)w[5] : 0;
  s->ids[lang] += valid ? unique : 0;
  s->destroyed[lang] += valid && w[7] == 0;
}
static struct session collect(unsigned mode) {
  struct session s = {0};
  s.mode = mode;
  void *warm = 0, *space = 0, *owner_space = 0;
  uint64_t task = 0, current_owner = 0;
  uint8_t *image = 0, *probe = 0;
  uint64_t *held = 0;
  int mounted = 0, window = 0;
  unsigned held_count = 0;
  unsigned first = mode == 3 ? 1 : 0, last = mode == 2 ? 0 : 1,
           expected_owners = (last - first + 1) * 4;
  unsigned used = 0, current_lang = 0, current_run = 0, terminated = 0;
  int owner_live = 0;
  uint64_t words[264] = {0};
  if ((s.error = oslab_space_create(&warm)))
    goto done;
  if ((s.error = oslab_space_destroy(warm)))
    goto done;
  warm = 0;
  oslab_judge_text(
      "\n[长时回收] 测量初始真实物理页容量，然后准备普通用户输入。\n");
  s.global_pages = page_capacity();
  image = oslab_heap_alloc(IMAGE_BYTES, 16);
  probe = oslab_heap_alloc(131072, 16);
  held = oslab_heap_alloc(OSLAB_JUDGE_POOL_PAGES * sizeof *held, 16);
  if (!image || !probe || !held) {
    s.error = -12;
    goto done;
  }
  if (oslab_course_input_copy("lab11-integration/soak/inputs/ramdisk.img", image,
                              IMAGE_BYTES) != IMAGE_BYTES) {
    s.error = -2;
    goto done;
  }
  int64_t probe_bytes = oslab_course_input_copy(
      "lab11-integration/soak/inputs/capacity/capacity.elf", probe, 131072);
  if (probe_bytes <= 0) {
    s.error = -2;
    goto done;
  }
  if ((s.error = oslab_minifs_mount(image, IMAGE_BYTES)))
    goto done;
  mounted = 1;
  const uint8_t *elf = 0;
  uint64_t bytes = 0;
  if ((s.error =
           oslab_minifs_lookup((const uint8_t *)"shell", 5, &elf, &bytes)))
    goto done;
  const struct oslab_argument arg = {(const uint8_t *)"shell", 5};
  if ((s.error = oslab_task_create_args(elf, bytes, 1, &arg, &task)))
    goto done;
  if ((s.error = oslab_task_address_space(task, &space)))
    goto done;
  if ((s.error = oslab_task_set_stdin_owner(task)))
    goto done;
  for (unsigned n = 0; n < 10000 && !s.shell.entered; n++) {
    s.run = oslab_task_run_once();
    if (s.run || !read_shell(space, &s))
      goto done;
  }
  if (!s.shell.entered) {
    s.error = -5;
    goto done;
  }
  /* entered的首次yield早于生产shell创建队列。再运行一个真实回合，
   * 使它在自己的prompt/read边界等待，前后容量都包含同一个shell队列。 */
  s.run = oslab_task_run_once();
  if (s.run || !read_shell(space, &s))
    goto done;
  oslab_judge_text(
      "\n[长时回收] "
      "shell已到真实read边界，测量同一shell持有时的任务、页与队列容量。\n");
  s.before_tasks = task_capacity(probe, (uint64_t)probe_bytes);
  s.before_pages = page_capacity();
  s.before_queues = queue_capacity();
  if (mode == 0 || mode == 1) {
    oslab_judge_text(
        "[长时回收] 持有剩余普通物理页，等待真实spawn不足后全部归还。\n");
    while (held_count < OSLAB_JUDGE_POOL_PAGES) {
      uint64_t pa = 0;
      s.pressure = oslab_page_alloc(&pa);
      if (s.pressure)
        break;
      held[held_count++] = pa;
    }
    s.held = held_count;
  }
  /* initial prompt已由正常容量probe调度到真实read阻塞。第一刺激直接送UART，
   * 后续命令只在生产shell输出下一个prompt后送，不依赖评判器选择。 */
  oslab_judge_text("[长时回收] "
                   "开始长负载与真实MQ完成等待：完整组8owner，每个256child；C/"
                   "R各自的测试用例执行4个owner。\n");
  const uint8_t prompt[] = "oslab> ";
  const char *first_command = (mode == 0 || mode == 1) ? "rm soak-missing\n"
                              : first                  ? "soak-r 0\n"
                                                       : "soak-c 0\n";
  /* 容量probe期间真实prompt可能无LF；控制区先换行以形成独立协议行。 */
  oslab_judge_text("\n");
  oslab_judge_input_uart((const uint8_t *)first_command, length(first_command));
  for (unsigned lang = first; lang <= last; lang++)
    for (unsigned run = 0; run < 4; run++) {
      if (!(mode == 0 || mode == 1) && lang == first && run == 0)
        continue;
      uint8_t command[] = "soak-c 0\n";
      command[5] = lang ? 'r' : 'c';
      command[7] = '0' + run;
      oslab_judge_input_uart_after(prompt, 7, command, 9);
    }
  if (mode == 0 || mode == 4) {
    oslab_judge_observe_begin("soak", "default");
    window = 1;
  }
  for (unsigned round = 0; round < ROUNDS; round++) {
    s.run = oslab_task_run_once();
    if (s.run || !read_shell(space, &s))
      goto done;
    while (used < s.shell.count && used < SHELL_EVENTS) {
      const struct shell_event *e = &s.shell.events[used++];
      if (e->kind == 1 && (name_is(e, "soak-c") || name_is(e, "soak-r")) &&
          e->returned > 0) {
        current_owner = (uint64_t)e->returned;
        current_lang = name_is(e, "soak-r");
        current_run = s.owners[current_lang];
        if (oslab_task_address_space(e->returned, &owner_space)) {
          s.error = -5;
          goto done;
        }
        owner_live = 1;
      }
      if (e->kind == 2 && used >= 2) {
        const struct shell_event *spawn = &s.shell.events[used - 2];
        if (name_is(spawn, "soak-c") || name_is(spawn, "soak-r")) {
          terminated++;
          s.completed[name_is(spawn, "soak-r")] +=
              complete(e, spawn->returned, 0);
        }
      }
    }
    /* detached owner可能真实异常并已reap；每回合先正常重新借用，
     * 不解引用已经失效的旧空间。缺少U结果仍由固定完成/计数检查判失败。 */
    if (owner_live && oslab_task_address_space(current_owner, &owner_space))
      owner_live = 0;
    if (owner_live) {
      if (oslab_space_copy_in(owner_space, words, owner_va[current_lang],
                              sizeof words) != (int64_t)sizeof words) {
        s.error = -5;
        goto done;
      }
      if (words[6]) {
        save_owner(&s, current_lang, current_run, words);
        owner_live = 0;
      }
    }
    if (s.shell.count && held_count) {
      while (held_count) {
        int32_t rc = oslab_page_free(held[--held_count]);
        if (rc)
          s.release = rc;
      }
    }
    if (terminated == expected_owners)
      break;
    if (s.shell.completed) {
      s.error = -5;
      goto done;
    }
    if (round == ROUNDS - 1) {
      s.error = -5;
      goto done;
    }
  }
  if (window)
    oslab_judge_output_end();
  window = 0;
  /* 与最初完全相同的shell仍存活，停在下一条命令前；probe不会消费未登记输入。 */
  oslab_judge_text(
      "\n[长时回收] 长负载已结束，保持同一个shell，复测真实可再分配容量。\n");
  s.after_tasks = task_capacity(probe, (uint64_t)probe_bytes);
  s.after_pages = page_capacity();
  s.after_queues = queue_capacity();
  oslab_judge_text("\n");
  oslab_judge_text(
      "[长时回收] "
      "输入缺失程序、cat缺失文件与exit，等待真实恢复并正常join清理。\n");
  oslab_judge_input_uart((const uint8_t *)"soak-absent\n", 12);
  oslab_judge_input_uart_after(prompt, 7,
                               (const uint8_t *)"cat soak-absent-file\n", 21);
  oslab_judge_input_uart_after(prompt, 7, (const uint8_t *)"exit\n", 5);
  if (mode == 0 || mode == 4) {
    oslab_judge_observe_begin("soak", "default");
    window = 1;
  }
  for (unsigned n = 0; n < 10000 && !s.shell.completed; n++) {
    s.run = oslab_task_run_once();
    if (s.run || !read_shell(space, &s))
      goto done;
  }
  if (!s.shell.completed)
    s.error = -5;
done:
  if (window)
    oslab_judge_output_end();
  while (held_count) {
    int32_t rc = oslab_page_free(held[--held_count]);
    if (rc)
      s.release = rc;
  }
  if (task)
    s.join = oslab_task_join(task, &s.status, &s.reason);
  s.clear = oslab_task_set_stdin_owner(0);
  if (mounted)
    s.unmount = oslab_minifs_unmount();
  if (warm)
    oslab_space_destroy(warm);
  oslab_heap_free(image);
  oslab_heap_free(probe);
  oslab_heap_free(held);
  s.final_pages = page_capacity();
  return s;
}
static void check(const char *id, const char *label, int64_t expected,
                  int64_t actual) {
  oslab_judge_check_i64(id, label, expected, actual);
}
static void evaluate(unsigned index, const struct session *s) {
  /* 非窗口测试用例的最后一个真实prompt可以没有LF；控制区另起协议行。 */
  oslab_judge_text("\n");
  check("session.error", oslab_judge_label("session.error"), oslab_judge_expected("session.error"), s->error);
  check("session.run", oslab_judge_label("session.run"), oslab_judge_expected("session.run"), s->run);
  check("shell.copy", oslab_judge_label("shell.copy"), sizeof s->shell, s->copy);
  check("shell.completed", oslab_judge_label("shell.completed"), oslab_judge_expected("shell.completed"), s->shell.completed);
  check("shell.join", oslab_judge_label("shell.join"), oslab_judge_expected("shell.join"), s->join);
  check("shell.status", oslab_judge_label("shell.status"), oslab_judge_expected("shell.status"), s->status);
  check("shell.reason", oslab_judge_label("shell.reason"), oslab_judge_expected("shell.reason"), s->reason);
  check("stdin.clear", oslab_judge_label("stdin.clear"), oslab_judge_expected("stdin.clear"), s->clear);
  check("fs.unmount", oslab_judge_label("fs.unmount"), oslab_judge_expected("fs.unmount"), s->unmount);
  check("cleanup.pages", oslab_judge_label("cleanup.pages"), oslab_judge_expected("cleanup.pages"), s->final_pages);
  unsigned count = (s->mode == 2 || s->mode == 3 ? 4 : 8) * 2 + 3 +
                   (s->mode == 0 || s->mode == 1);
  check("events.count", oslab_judge_label("events.count"), count, s->shell.count);
  int same = s->shell.events[0].queue > 0;
  for (unsigned i = 1; i < s->shell.count && i < SHELL_EVENTS; i++)
    if (s->shell.events[i].queue != s->shell.events[0].queue)
      same = 0;
  check("queue.same", oslab_judge_label("queue.same"), oslab_judge_expected("queue.same"), same);
  if (index == 1) {
    check("pressure.exhausted", oslab_judge_label("pressure.exhausted"), oslab_judge_expected("pressure.exhausted"), s->pressure);
    check("pressure.held", oslab_judge_label("pressure.held"), oslab_judge_expected("pressure.held"), s->held > 0);
    check("pressure.release", oslab_judge_label("pressure.release"), oslab_judge_expected("pressure.release"), s->release);
    check("pressure.spawn", oslab_judge_label("pressure.spawn"), oslab_judge_expected("pressure.spawn"), s->shell.events[0].returned);
    check("owners.runs", oslab_judge_label("owners.runs"), oslab_judge_expected("owners.runs"), s->owners[0] + s->owners[1]);
    check("children.records", oslab_judge_label("children.records"), oslab_judge_expected("children.records"), s->records[0] + s->records[1]);
    check("owners.completed", oslab_judge_label("owners.completed"), oslab_judge_expected("owners.completed"), s->completed[0] + s->completed[1]);
    check("owners.queues", oslab_judge_label("owners.queues"), oslab_judge_expected("owners.queues"), s->destroyed[0] + s->destroyed[1]);
  }
  if (index == 2 || index == 3) {
    unsigned lang = index - 2;
    check("owners.runs", oslab_judge_label("owners.runs"), oslab_judge_expected("owners.runs"), s->owners[lang]);
    check("children.records", oslab_judge_label("children.records"), oslab_judge_expected("children.records"), s->records[lang]);
    check("children.ids", oslab_judge_label("children.ids"), oslab_judge_expected("children.ids"), s->ids[lang]);
    check("owners.queues", oslab_judge_label("owners.queues"), oslab_judge_expected("owners.queues"), s->destroyed[lang]);
    check("owners.completed", oslab_judge_label("owners.completed"), oslab_judge_expected("owners.completed"), s->completed[lang]);
  }
  if (index == 4) {
    unsigned n = s->shell.count;
    const struct shell_event *e =
        n >= 3 ? &s->shell.events[n - 3] : &s->shell.events[0];
    check("missing.spawn", oslab_judge_label("missing.spawn"), oslab_judge_expected("missing.spawn"), e->returned);
    check("missing.name", oslab_judge_label("missing.name"), oslab_judge_expected("missing.name"), name_is(e, "soak-absent"));
    check("followup.spawn", oslab_judge_label("followup.spawn"), oslab_judge_expected("followup.spawn"), n >= 3 && name_is(e + 1, "cat") && (e + 1)->returned > 0);
    check("followup.completion", oslab_judge_label("followup.completion"), oslab_judge_expected("followup.completion"), n >= 3 && complete(e + 2, (e + 1)->returned, 1));
  }
  if (index == 5) {
    /* 活跃shell及其页表、队列的占用由学生实现决定；检查同次长负载前后
     * 能否恢复真实容量，不能把参考内核某次测得的数量当作公开API要求。 */
    check("baseline.pages", oslab_judge_label("baseline.pages"), s->before_pages, s->after_pages);
    check("baseline.queues", oslab_judge_label("baseline.queues"), s->before_queues, s->after_queues);
    check("baseline.tasks", oslab_judge_label("baseline.tasks"), s->before_tasks, s->after_tasks);
    check("baseline.valid", oslab_judge_label("baseline.valid"), oslab_judge_expected("baseline.valid"), s->before_pages > 0 && s->before_queues > 0 && s->before_tasks > 0);
    check("owners.completed", oslab_judge_label("owners.completed"), oslab_judge_expected("owners.completed"), s->completed[0] + s->completed[1]);
    check("children.records", oslab_judge_label("children.records"), oslab_judge_expected("children.records"), s->records[0] + s->records[1]);
  }
  if (s->error == -38 || s->run == -38 || s->copy == -38 || s->join == -38 ||
      s->unmount == -38 || s->clear == -38 || s->before_tasks == -38 ||
      s->after_tasks == -38)
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "普通空间/任务/文件API实际返回-ENOSYS");
  else if (index == 5 && (s->before_tasks == -75 || s->after_tasks == -75))
    oslab_judge_case_incomplete(
        "PREREQUISITE",
        "普通任务容量实测达到本轮OSLAB_JUDGE_POOL_PAGES个probe上限，未取得耗尽边界");
  else
    oslab_judge_case_end();
}
static void begin(unsigned index) {
  oslab_judge_case_begin(11, "soak", ids[index - 1], names[index - 1], "default",
                         "main");
}
static void run_case(unsigned index) {
  begin(index);
  struct session s = collect(index);
  evaluate(index, &s);
}
void oslab_judge_lab_11_group_soak_testcase(void) {
  /* 恢复测试用例包含长负载前置和两个精确UART观察；其余四项使用同session实际事实。 */
  begin(4);
  struct session s = collect(0);
  evaluate(4, &s);
  for (unsigned index = 1; index <= 5; index++) {
    if (index == 4)
      continue;
    begin(index);
    evaluate(index, &s);
  }
}
void oslab_judge_lab_11_case_soak_exhaustion_rollback_and_recovery_testcase(
    void) {
  run_case(1);
}
void oslab_judge_lab_11_case_soak_repeated_c_testcase(void) { run_case(2); }
void oslab_judge_lab_11_case_soak_repeated_rust_testcase(void) { run_case(3); }
void oslab_judge_lab_11_case_soak_missing_entry_recovery_testcase(void) {
  run_case(4);
}
void oslab_judge_lab_11_case_soak_same_run_resource_baseline_testcase(void) {
  run_case(5);
}
