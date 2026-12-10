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

#include "console.h"
#include "run.h"

/* Where the list is, under the root: a host folder beside services/, not a SINTRAN file. */
#define SX_INITIAL_COMMANDS_FILE "SINTRANX/initial-commands.txt"

/**
 * @brief Read <root>/SINTRANX/initial-commands.txt (one command a line, as LIST-INITIAL-COMMANDS
 *        prints it; empty lines are skipped), give the list to ndmonlib
 *        (mon_initial_commands_add, which LIST-INITIAL-COMMANDS reads), then carry out each line
 *        in order as SYSTEM on the kernel thread, through ndmonlib's command line, in a session
 *        of its own (no terminal number) that writes to the console given.
 *
 * Real SINTRAN III runs its initial commands as SYSTEM when the system starts (lane 2: the
 * pack's four lines, then "BATCH NUMBER = 1" at boot, nd-lang
 * docs/measurements/batch-and-initial-commands-lane2-2026-12-09.md), and goes on with the next line
 * after one that fails. Each line prints its own text on terminal 1, before the boot banner: no echo
 * of the line, no number, no heading, and without the last CR LF the same line typed at @ has before
 * the prompt (nd-lang docs/measurements/initial-command-fails-lane2-2026-12-10.md): an unknown name
 * gives "NAME" CR LF NO SUCH FILE NAME CR LF, as it is looked up as a program file at @.
 * A line sintranx cannot carry out (ENTER-DIRECTORY, APPEND-BATCH, a program named as a command, a
 * command that asks a question) is not done, prints nothing, and the log names it and why (BUGS S41);
 * what real SINTRAN prints for those is not measured (src/docs/PLAN.md D15).
 *
 * @param r       The runner.
 * @param console Where the lines' texts go: the app gives terminal 1's console, kept from boot
 *                (console1.h); NULL: a console of its own that nobody sees. Not closed or freed here.
 * @param done    Gets the number of lines carried out (may be NULL).
 * @param total   Gets the number of lines in the file (may be NULL).
 * @return 0 when the file was read (also when it is missing: no initial commands), -1 when it
 *         could not be read or a line does not fit ndmonlib's list (the log says why; nothing
 *         is carried out then).
 */
int sx_initial_commands_run(SxRunner *r, SxConsole *console, size_t *done, size_t *total);

/**
 * @brief How much of one initial command's text, as the same line typed at @ prints it (after the
 *        echo), real SINTRAN III prints on terminal 1 at boot: all of it, but not a last empty line
 *        before the prompt. The five forms measured on lane 2 (nd-lang
 *        docs/measurements/initial-command-fails-lane2-2026-12-10.md) all follow that rule:
 *        "XYZZY-NONE" CR LF NO SUCH FILE NAME CR LF CR LF and CR LF ILLEGAL PARAMETER CR LF CR LF
 *        lose their last CR LF; CR LF UNIT OCCUPIED CR LF and CR LF BATCH NUMBER = 1 CR LF are kept
 *        whole; SET-ERROR-DEVICE's CR LF alone gives nothing.
 * @param text The text; NULL gives 0.
 * @param n    Its length.
 * @return How many of its first bytes are printed.
 */
size_t sx_initial_commands_boot_text(const char *text, size_t n);

#endif
