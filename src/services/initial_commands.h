/*
 * initial_commands.h - SINTRAN III's initial commands (start-up commands): the list kept in
 * <root>/SINTRANX/initial-commands.txt, given to ndmonlib (mon_batch.h) and carried out at boot.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_INITIAL_COMMANDS_H
#define SX_INITIAL_COMMANDS_H

#include <stddef.h>

#include "run.h"

/* Where the list is, under the root: a host folder beside services/, not a SINTRAN file. */
#define SX_INITIAL_COMMANDS_FILE "SINTRANX/initial-commands.txt"

/**
 * @brief Read <root>/SINTRANX/initial-commands.txt (one command a line, as LIST-INITIAL-COMMANDS
 *        prints it; empty lines are skipped), give the list to ndmonlib
 *        (mon_initial_commands_add, which LIST-INITIAL-COMMANDS reads), then carry out each line
 *        in order as SYSTEM on the kernel thread, through ndmonlib's command line, in a session
 *        of its own whose console is never shown.
 *
 * Real SINTRAN III runs its initial commands as SYSTEM when the system starts (lane 2: the
 * pack's four lines, then "BATCH NUMBER = 1" at boot, nd-lang
 * docs/measurements/batch-and-initial-commands-lane2-2026-12-09.md). A line sintranx cannot
 * carry out (ENTER-DIRECTORY, APPEND-BATCH, a command that asks a question) is not done, and the
 * log names it and why (BUGS S41). What real SINTRAN does when an initial command fails is NOT
 * measured; sintranx goes on with the next line and does nothing else.
 *
 * @param r     The runner.
 * @param done  Gets the number of lines carried out (may be NULL).
 * @param total Gets the number of lines in the file (may be NULL).
 * @return 0 when the file was read (also when it is missing: no initial commands), -1 when it
 *         could not be read or a line does not fit ndmonlib's list (the log says why; nothing
 *         is carried out then).
 */
int sx_initial_commands_run(SxRunner *r, size_t *done, size_t *total);

#endif
