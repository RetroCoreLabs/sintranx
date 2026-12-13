/*
 * users_tool.h - "Users", SYSTEM's tool to look after the users: a native program whose window is
 * made through MON 175B (window-call-design.md), as the Services tool's is (services_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-03: user management is "commands first, then a window". The commands
 * CREATE-USER, DELETE-USER and GIVE-USER-SPACE are ndmonlib's (mon_command_line.c, measured on
 * lane 2); this window has no second way to do what they do. Every button types the command line
 * through sx_session_line_begin, the same call the @ prompt uses, in a session of the tool's own
 * (sx_session_create_plain) on the kernel thread. What ndmonlib prints for it (a refusal such as
 * USER ALREADY EXISTS) is shown as it was printed; a form ndmonlib has not measured is shown with
 * ndmonlib's reason. Delete asks first, in a system question box (SX_WIN_FLAG_SYSTEM) naming the
 * user. The window wears the system band, as the Services window does (SxNativeProgram.system).
 *
 * The list: each user of the root's user file in the order of its slots (as LIST-USERS lists
 * them), with the pages reserved and the pages used. "?" where ndmonlib does not know the number
 * (no key in USERS.JSON). Read on the kernel thread through ndmonlib's mon_config calls.
 *
 * Threads: the program's own thread for the window; every ndmonlib step on the kernel thread.
 */
#ifndef USERS_TOOL_H
#define USERS_TOOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native_programs.h"
#include "run.h"

#define SX_USERS_ROW_MAX 64 /* one row of the list */
#define SX_USERS_ASK     1  /* sx_users_act: ask first */

/** What a button asks for. */
typedef enum
{
    SX_USERS_CREATE = 0, /* CREATE-USER name */
    SX_USERS_DELETE,     /* DELETE-USER name, after the question */
    SX_USERS_GIVE,       /* GIVE-USER-SPACE name,pages */
    SX_USERS_TAKE,       /* TAKE-USER-SPACE name,pages */
    SX_USERS_CLEAR       /* CLEAR-PASSWORD name, after the question (PLAN J3): SYSTEM's way to
                          * reset a password on lane 2 - it can only clear it; the user logs in
                          * with an empty password and sets a new one with CHANGE-PASSWORD (nd-lang
                          * docs/measurements/clear-password-lane2-2026-12-12.md) */
} SxUsersAction;

/** The tool's way to the commands: a session of its own and what ndmonlib printed in it. */
typedef struct SxUsersDoor SxUsersDoor;

/**
 * @brief The directory's line: the pages of PACK-ONE given to no user (ndmonlib
 *        mon_config_get_unreserved_pages, USERS.JSON's "ndfs.directory_pages_unreserved", the
 *        pool GIVE-USER-SPACE takes from and TAKE-USER-SPACE gives back to), read on the kernel
 *        thread; "not set" when USERS.JSON has no such count.
 * @param d The door.
 * @param out Gets the line.
 * @param n Room in out.
 */
void sx_users_directory_line(SxUsersDoor *d, char *out, size_t n);

/**
 * @brief Open the tool's session: a console that keeps what is written to it, a plain session
 *        on it (sx_session_create_plain).
 * @param r The runner.
 * @param user Who acts; ndmonlib refuses the commands to all but SYSTEM.
 * @param login The log-in session it belongs to, 0 none.
 * @return The door, or NULL.
 */
SxUsersDoor *sx_users_door_open(SxRunner *r, const char *user, uint32_t login);

/** @brief Close the door and its session; NULL does nothing. */
void sx_users_door_close(SxUsersDoor *d);

/**
 * @brief Type one command line through ndmonlib's command list in the door's session, as at the
 *        @ prompt (sx_session_line_begin), for another tool that has the same kind of door.
 * @param d The door.
 * @param line The whole line, every parameter given.
 * @param why Gets what ndmonlib printed, on one line; or why the line was not carried out (it
 *            asked a question, a form ndmonlib has not built).
 * @param whyn Room in why.
 * @return 0 carried out and printed nothing but line ends; -1 otherwise.
 */
int sx_users_door_line(SxUsersDoor *d, const char *line, char *why, size_t whyn);

/**
 * @brief Carry out a button's action through ndmonlib's command, as typed at the @ prompt.
 * @param d The door.
 * @param a The action.
 * @param name The user name, as typed in the field.
 * @param pages SX_USERS_GIVE and SX_USERS_TAKE: the number of pages, as typed; else not used.
 * @param asked SX_USERS_DELETE, SX_USERS_CLEAR: the question was answered yes.
 * @param why Gets what was done, the question to ask (SX_USERS_ASK), or why it was refused:
 *            ndmonlib's printed text as it is, or its reason for a form not measured.
 * @param whyn Room in why.
 * @return 0 done; SX_USERS_ASK ask the question in why and call again with asked true; -1 refused.
 */
int sx_users_act(SxUsersDoor *d, SxUsersAction a, const char *name, const char *pages,
                 bool asked, char *why, size_t whyn);

/**
 * @brief The list's rows: name, pages reserved, pages used ("?" not known), in slot order.
 * @param d The door.
 * @param rows Gets the rows.
 * @param max Room in rows.
 * @return How many rows.
 */
size_t sx_users_rows(SxUsersDoor *d, char rows[][SX_USERS_ROW_MAX], size_t max);

/**
 * @brief The name in a row made by sx_users_rows.
 * @param row The row.
 * @param name Gets the name.
 * @param n Room in name.
 */
void sx_users_row_name(const char *row, char *name, size_t n);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Users"; the host given
 *        to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_users_tool_program(void);

#endif /* USERS_TOOL_H */
