#include "common.h"
#include "oslab/syscall.h"

/* Parse a nonempty unsigned decimal argument; leave *value untouched on error. */
int mq_test_decimal(const char *text, uint64_t *value) {
  if (!text || !*text || !value)
    return 0;
  uint64_t result = 0;
  for (const char *cursor = text; *cursor; ++cursor) {
    if (*cursor < '0' || *cursor > '9')
      return 0;
    unsigned digit = (unsigned)(*cursor - '0');
    if (result > (UINT64_MAX - digit) / 10)
      return 0;
    result = result * 10 + digit;
  }
  *value = result;
  return 1;
}

/* Keep logs bounded and exact: each caller supplies a short newline-terminated marker. */
void mq_test_mark(const char *text) {
  uint64_t length = 0;
  while (text[length] && length < 32)
    ++length;
  if (length == 32 || oslab_sys_write(1, text, length) != (int64_t)length)
    mq_test_fail();
}

/* All role-side validation failures are visible as a nonzero process exit. */
void mq_test_fail(void) {
  oslab_sys_exit(1);
}
