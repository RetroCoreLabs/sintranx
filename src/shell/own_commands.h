/*
 * own_commands.h - the commands sintranx carries out itself at the @ prompt, which SINTRAN III
 * does not have: EXPLAIN and DESCRIBE (the same command), which print a command's description
 * from the SINTRAN help file (help/sx_help.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * They are given to ndmonlib's mon_command_begin as the host's own list. ndmonlib looks at that
 * list only when the name fits no SINTRAN III command (mon_command_line.h), so a short form of a
 * real command never changes: EXP stays EXPAND-FILE and DE stays AMBIGUOUS COMMAND; EXPLAIN is
 * reached from EXPL on, DESCRIBE from DES on (test_run.c test_shell_own_forms checks every form).
 */
#ifndef SX_OWN_COMMANDS_H
#define SX_OWN_COMMANDS_H

#include <stddef.h>

#define SX_OWN_EXPLAIN  0 /* index of EXPLAIN in g_sx_own_commands */
#define SX_OWN_DESCRIBE 1 /* index of DESCRIBE: the same command */

/* Full names, upper case. */
extern const char *const g_sx_own_commands[];
extern const size_t g_sx_own_command_count;

#endif
