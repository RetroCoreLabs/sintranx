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

/**
 * @brief Run the command line on a console until its input ends (the window closes).
 * @param con The console: keys in, text out.
 * @return 0 when the input ended; -1 when con is NULL.
 */
int sx_shell_run(SxConsole *con);

#endif
