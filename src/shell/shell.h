/*
 * shell.h - the sintranx command line: one per terminal, run on that terminal's own thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * What it does today: prints the @ prompt, reads a line with the modern line editor
 * (line_editor.h: history, cursor keys, TAB completion), finds the command with SINTRAN III's
 * abbreviation rule (command_lookup.h) and says what it found. No command does its work yet;
 * each one answers with its full name and "not in sintranx yet". Running programs (:PROG,
 * :BPUN on nd100x, :DOM on nd500x) waits for the emulators' run-one-program call
 * (src/docs/emulator-run-program-request.md). A running program reads and writes its terminal
 * through ndmonlib's SINTRAN III terminal driver, not through the shell's line editor.
 */
#ifndef SX_SHELL_H
#define SX_SHELL_H

#include "console.h"
#include "run.h"

/**
 * @brief Run the command line on a console until its input ends (the window closes) or EXIT
 *        is typed (sintranx's own command: the window is to be closed).
 *
 * A name that is no command is looked for as a program in the runner's root (sx_program_find)
 * and run in the terminal's session, the rest of the line as its command text (MON 12B).
 *
 * @param con     The console: keys in, text out.
 * @param runner  Runs programs; NULL: programs cannot be run (the unit tests).
 * @param session The terminal's SINTRAN session; NULL when runner is NULL.
 * @return 0 when the input ended; 1 on EXIT; -1 when con is NULL.
 */
int sx_shell_run(SxConsole *con, SxRunner *runner, SxSession *session);

#endif
