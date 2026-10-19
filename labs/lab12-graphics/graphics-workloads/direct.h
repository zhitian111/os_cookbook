#ifndef OSLAB_GRAPHICS_DIRECT_H
#define OSLAB_GRAPHICS_DIRECT_H
#include "../../lab4-memory/sv39/memory.h"
#include "../../support/judge/protocol.h"
#include "../dma/graphics_api.h"
#include "result.h"
#include <stddef.h>
#include <stdint.h>
struct graphics_argument {
  const uint8_t *bytes;
  uint64_t length;
};
int32_t oslab_task_create_args(const uint8_t *, uint64_t, uint64_t,
                               const struct graphics_argument *, uint64_t *);
int32_t oslab_task_address_space(uint64_t, void **);
int32_t oslab_task_run(void);
int32_t oslab_task_run_once(void);
int32_t oslab_task_join(uint64_t, int32_t *, uint32_t *);
int32_t oslab_uart_try_get(void);
void graphics_step(const char *);
int graphics_check(const char *, const char *, int64_t, int64_t);
void graphics_begin(unsigned);
void graphics_end(void);
uint64_t graphics_capacity(void);
unsigned graphics_hold(void);
void graphics_restore(unsigned);
void graphics_ack(uint8_t);
void graphics_capture(const char *, unsigned, unsigned);
struct graphics_task {
  uint64_t id;
  void *space;
  uint64_t result;
};
int graphics_create(struct graphics_task *, unsigned);
int graphics_read(struct graphics_task *, struct graphics_result *);
int graphics_command(struct graphics_task *, uint64_t);
void graphics_join(struct graphics_task *);
void graphics_display(unsigned);
void graphics_dma_alignment(void);
void graphics_dma_device(void);
#endif
