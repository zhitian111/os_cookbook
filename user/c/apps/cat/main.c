/* SPDX-License-Identifier: MIT */
#include <stdint.h>

#include "oslab/file.h"
#include "oslab/syscall.h"
#include "oslab/syscall_contract.h"
#include "oslab_abi.h"

#if OSLAB_MINIFS_SLOT_SIZE < 1
#error "MiniFS file capacity must be positive"
#endif

/* The whole-file buffer belongs in .bss, not on the fixed user stack. */
static uint8_t file_buffer[OSLAB_MINIFS_SLOT_SIZE];

static uint64_t literal_length(const char *text) {
  uint64_t length = 0;
  while (text[length] != '\0') ++length;
  return length;
}

static int write_all(const uint8_t *data, uint64_t length) {
  uint64_t offset = 0;
  while (offset < length) {
    uint64_t remaining = length - offset;
    int64_t result = oslab_sys_write(OSLAB_CONTRACT_STDOUT_FD,
                                     data + offset, remaining);
    if (result <= 0 || (uint64_t)result > remaining) return -1;
    offset += (uint64_t)result;
  }
  return 0;
}

static void diagnostic(const char *message) {
  (void)write_all((const uint8_t *)message, literal_length(message));
}

/* the whole-file ABI's flat ASCII name grammar; stop before accessing byte 49. */
static uint64_t valid_name_length(const char *name) {
  uint64_t length = 0;
  if (name == 0) return 0;
  while (length <= OSLAB_MINIFS_NAME_BYTES && name[length] != '\0') {
    unsigned char byte = (unsigned char)name[length];
    int alnum = (byte >= 'A' && byte <= 'Z') ||
                (byte >= 'a' && byte <= 'z') ||
                (byte >= '0' && byte <= '9');
    if (!alnum && (length == 0 ||
                   (byte != '.' && byte != '_' && byte != '-'))) return 0;
    ++length;
  }
  if (length == 0 || length > OSLAB_MINIFS_NAME_BYTES) return 0;
  return length;
}

int main(int argc, char **argv) {
  if (argc != 2 || argv == 0 || argv[1] == 0) {
    diagnostic("usage: cat NAME\n");
    return 2;
  }

  uint64_t name_length = valid_name_length(argv[1]);
  if (name_length == 0) {
    diagnostic("cat: invalid name\n");
    return 1;
  }

  int64_t file_length = oslab_sys_file_read(argv[1], name_length,
                                             file_buffer,
                                             sizeof(file_buffer));
  if (file_length == -OSLAB_ENOENT) {
    diagnostic("cat: file not found\n");
    return 1;
  }
  if (file_length < 0 || (uint64_t)file_length > sizeof(file_buffer)) {
    diagnostic("cat: read failed\n");
    return 1;
  }
  if (write_all(file_buffer, (uint64_t)file_length) != 0) {
    diagnostic("cat: write failed\n");
    return 1;
  }
  return 0;
}
