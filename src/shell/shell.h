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
 * A name that is no command is looked for as a program (sx_session_program)
 * and run in the terminal's session, the rest of the line as its command text (MON 12B).
 *
 * @param con     The console: keys in, text out.
 * @param runner  Runs programs; NULL: programs cannot be run (the unit tests).
 * @param session The terminal's SINTRAN session; NULL when runner is NULL.
 * @return 0 when the input ended; 1 on EXIT; 2 after a LOGOUT; -1 when con is NULL.
 */
int sx_shell_run(SxConsole *con, SxRunner *runner, SxSession *session);

/**
 * @brief Carry out the lines of the job running in the session (a batch job, begun by ndmonlib's
 *        mon_batch_job_begin), each as if typed at the @ prompt, until the job's end. The job
 *        is not ended here: the caller ends it (mon_batch_job_end).
 * @param con     The session's console (a batch session's has no window).
 * @param runner  Runs programs.
 * @param session The session.
 * @param why     Gets why, when the result is MON_MODE_STOP (a form not measured).
 * @param why_max Size of why.
 * @return MON_MODE_END or MON_MODE_STOP.
 */
int sx_shell_job_lines(SxConsole *con, SxRunner *runner, SxSession *session, char *why,
                       size_t why_max);

#endif
