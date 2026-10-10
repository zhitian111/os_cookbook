/* 课程内部结果，全部由公开driver从真实功能返回生成；学生不填写。 */
#ifndef OSLAB_CORE_RESULT_H
#define OSLAB_CORE_RESULT_H
#include <stdint.h>
struct oslab_core_result {
  uint64_t magic, complete, passed, api_return, task_id, user_status,
      user_reason;
  uint64_t input_unchanged, old_seed_ok, clean_retry_ok, metadata_ok,
      case_index;
};
extern volatile struct oslab_core_result oslab_core_result;
#endif
