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
 * @brief Run the command line on a console until its input ends (the window closes) or the
 *        user logs out (LOGOUT). EXIT is looked up as a program name, as SINTRAN III does.
 *
 * A name that is no command is looked for as a program (sx_session_program)
 * and run in the terminal's session, the rest of the line as its command text (MON 12B).
 *
 * @param con     The console: keys in, text out.
 * @param runner  Runs programs; NULL: programs cannot be run (the unit tests).
 * @param session The terminal's SINTRAN session; NULL when runner is NULL.
 * @return 0 when the input ended; 2 after a LOGOUT; -1 when con is NULL.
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

/**
 * @brief The program names TAB offers for the first word of a line: every NAME.PROG in the
 *        user's folder of the root, then in SYSTEM's - the two places and the one type a bare
 *        program name is looked for in (ndmonlib mon_command_program: no type means :PROG only).
 *        A name in both folders is given once. Upper case, without the type.
 * @param root The SINTRAN root folder.
 * @param user The logged-in user; NULL or empty: SYSTEM's folder only.
 * @param word The start typed (upper case); empty: every program.
 * @param out  Receives pointers to the names; they stay valid until the next call on the same
 *             thread.
 * @param max  Room in out.
 * @return How many names match (may be more than max; out holds the first max).
 */
size_t sx_shell_program_names(const char *root, const char *user, const char *word,
                              const char **out, size_t max);

#endif
