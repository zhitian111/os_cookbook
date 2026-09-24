/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_SHELL_PARSER_H
#define OSLAB_SHELL_PARSER_H

#include <stdint.h>
#include "oslab_abi.h"

#define OSLAB_SHELL_LINE_BYTES OSLAB_SPAWN_MAXIMUM_AGGREGATE_ARGUMENT_BYTES_INCLUDING_NULS
#define OSLAB_SHELL_ARGUMENT_SLOTS (OSLAB_SPAWN_MAXIMUM_ARGC_INCLUDING_ARGV0 - 1U)

enum oslab_shell_result {
  OSLAB_SHELL_EMPTY = 0,
  OSLAB_SHELL_SPAWN = 1,
  OSLAB_SHELL_EXIT = 2,
  OSLAB_SHELL_TOO_LONG = -1,
  OSLAB_SHELL_SYNTAX = -2,
  OSLAB_SHELL_BAD_NAME = -3,
  OSLAB_SHELL_TOO_MANY_ARGS = -4,
  OSLAB_SHELL_ARG_TOO_LONG = -5,
  OSLAB_SHELL_ARG_BYTES = -6,
  OSLAB_SHELL_EXIT_ARGS = -7,
  OSLAB_SHELL_BAD_INPUT = -8,
};

/* The caller fills line[0..length). A single trailing LF or CRLF is allowed.
 * On success the line is split in place, and arguments excludes argv[0].
 * A failed parse clears all result metadata; the caller may reuse this object. */
struct oslab_shell_command {
  char line[OSLAB_SHELL_LINE_BYTES];
  const char *program_name;
  uint64_t program_name_length;
  struct oslab_spawn_arg arguments[OSLAB_SHELL_ARGUMENT_SLOTS];
  uint64_t argument_count;
};

enum oslab_shell_result oslab_shell_parse(struct oslab_shell_command *command,
                                         uint64_t length);

#endif
