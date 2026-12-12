/*
 * terminals_tool.h - "Terminals", the Control Panel's window on the terminals of this SINTRAN
 * (PLAN J5): a native program whose window is made through MON 175B (window-call-design.md), as
 * the Users tool's is (users_tool.h). Read-only: it shows, it changes nothing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * One row for each terminal of ndmonlib's terminal list (MonSystem.terminals, in terminal order,
 * as mon_system_set_terminals set it), every field read from ndmonlib's records on the kernel
 * thread:
 *  - Number: the logical device number, octal with a B, as SINTRAN prints it;
 *  - User: the user logged in there (MonSession.logged_in, .user); empty when none;
 *  - Type: the terminal type word with its name from the VTM file (mon_vtm_name). For a terminal
 *    with a session: the session's own terminal (device 1, where 16B GetTerminalType reads it,
 *    run.h sx_session_terminal_type); for one with none: MonSystem.terminal_type_free. 0 is shown
 *    as "not set";
 *  - Where: "console" for terminal 1, "TAD" for a terminal access device (mon_terminal_is_tad, a
 *    log-in over XMSG), "in use" for another terminal with a session (a terminal window or a
 *    network line: run.c makes both and this record does not tell them apart), "free" otherwise;
 *  - Background: its background program BAKnn (MonSession.background_no, or
 *    MonSystem.background_terminal for a terminal that has had one and has no session now);
 *  - Mode: the 52B terminal mode word, octal (MonSystem.terminal_mode, by place in the list).
 *
 * Threads: the program's own thread for the window; the rows are read on the kernel thread.
 */
#ifndef TERMINALS_TOOL_H
#define TERMINALS_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"

#define SX_TERMINALS_ROW_MAX 96 /* one row of the list */

/**
 * @brief The list's heading, lined up with the rows of sx_terminals_rows.
 * @param out Gets the heading.
 * @param n Room in out.
 */
void sx_terminals_heading(char *out, size_t n);

/**
 * @brief The rows of the list, one for each terminal of ndmonlib's terminal list, in its order.
 * @param r The runner (its kernel thread reads the records).
 * @param rows Gets the rows.
 * @param max Room in rows.
 * @return How many rows; 0 when r is NULL or the kernel did not run the read.
 */
size_t sx_terminals_rows(SxRunner *r, char rows[][SX_TERMINALS_ROW_MAX], size_t max);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Terminals"; the host
 *        given to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_terminals_tool_program(void);

#endif /* TERMINALS_TOOL_H */
