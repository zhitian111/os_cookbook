#include "oslab/app.h"
#include <stdint.h>

/* Validate the exact argument vector copied by spawn, then return status 23
 * so the parent can distinguish this completion from a normal status 0. */
volatile uint64_t spawn_child_data_anchor = 1;

int main(int argc, char **argv) {
  /* Returns 1/2 identify a malformed argv vector or mismatched copied args. */
  if (argc != 4 || spawn_child_data_anchor != 1 || argv == 0 || argv[0] == 0 ||
      argv[1] == 0 || argv[2] == 0 || argv[3] == 0 || argv[4] != 0)
    return 1;
  if (oslab_strcmp(argv[0], "spawn-c-child") != 0 ||
      oslab_strcmp(argv[1], "alpha") != 0 ||
      oslab_strcmp(argv[2], "two words") != 0 || argv[3][0] != 0)
    return 2;
  /* The empty third argument is intentional; the parent observes status 23. */
  /* fd 1 carries a UART confirmation; status 23 is the completion verdict. */
  (void)oslab_sys_write(
      1,
      "[实验十/C子任务] 程序名、alpha、two words及空参数均正确，退出值23。\n",
      sizeof("[实验十/C子任务] 程序名、alpha、two "
             "words及空参数均正确，退出值23。\n") -
          1);
  return 23;
}
