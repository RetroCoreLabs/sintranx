/*
 * terminals_tool.h - "Terminals", the Control Panel's window on the terminals of this SINTRAN
 * (PLAN J5): a native program whose window is made through MON 175B (window-call-design.md), as
 * the Users tool's is (users_tool.h). It shows the terminals and sets a terminal's type through
 * ndmonlib's SET-TERMINAL-TYPE (sx_terminals_set_type), nothing else.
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
 *  - Type: the terminal type word (CTTYP) with its name from the VTM file (mon_vtm_name), from the
 *    terminal's record in ndmonlib's logical-device database (mon_device_records.h
 *    mon_device_record): the type belongs to the terminal, logged in or not. 0 is shown as
 *    "not set";
 *  - Where: "console" for terminal 1, "TAD" for a terminal access device (mon_terminal_is_tad, a
 *    log-in over XMSG), "window" for another terminal whose session is a terminal window,
 *    "line" for one whose session is at the other end of a network line (run.h
 *    sx_runner_terminal_is_line), "free" otherwise;
 *  - Background: its background program BAKnn (MonSession.background_no, or
 *    MonSystem.background_terminal for a terminal that has had one and has no session now);
 *  - Mode: the 52B terminal mode word, octal, from the same record.
 *
 * Threads: the program's own thread for the window; the rows are read on the kernel thread.
 */
#ifndef TERMINALS_TOOL_H
#define TERMINALS_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"
#include "users_tool.h"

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
 * @brief Set a terminal's type: the line SET-TERMINAL-TYPE <number>,<type> typed in the door's
 *        session through ndmonlib's command list, as at the @ prompt. What it prints and refuses is
 *        ndmonlib's, as measured on lane 2 (nd-lang docs/measurements/set-terminal-type-other-2026-12-09.md):
 *        SYSTEM sets any terminal of the list; another user gets YOU ARE NOT AUTHORIZED TO DO THIS
 *        (the door's session is on no terminal, so every number names another terminal); a number
 *        that is no terminal, or a type that is not a decimal number, ILLEGAL PARAMETER.
 * @param d The door (users_tool.h), a session as the tool's user.
 * @param terminal The number as the list shows it (octal with a B) or decimal.
 * @param type The type, as typed; passed on as one parameter.
 * @param why Gets "Terminal <terminal>: type <type> set.", ndmonlib's text, or what to type.
 * @param whyn Room in why.
 * @return 0 set; -1 refused or not typed right.
 */
int sx_terminals_set_type(SxUsersDoor *d, const char *terminal, const char *type, char *why,
                          size_t whyn);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Terminals"; the host
 *        given to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_terminals_tool_program(void);

#endif /* TERMINALS_TOOL_H */
