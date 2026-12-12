/*
 * inspector.h - "Inspector", SYSTEM's read-only window on the records ndmonlib keeps for this
 * SINTRAN (PLAN O10): a native program whose window is made through MON 175B
 * (window-call-design.md), as the Terminals tool's is (terminals_tool.h). It shows, it changes
 * nothing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The records are grouped; each group is one kind of record, and each kind describes its fields
 * in ONE table (inspector.c FIELDS_*): a field's name, its width and how it is read. The same
 * table makes the window's heading and rows and the text of the MCP tool `inspect`
 * (sx_inspect_text), so the two cannot differ. The groups:
 *  - Sessions: ndmonlib's session list (MonSystem.sessions);
 *  - Programs: each session's program now running (MonSession.program, when a loader gave it);
 *  - Terminals: ndmonlib's terminal list (MonSystem.terminals) with each terminal's record in the
 *    logical-device database (mon_device_records.h: the 52B mode, the type CTTYP, and whether the
 *    type was set by 17B while no session was on the terminal);
 *  - TADs: the terminal access devices (MonSystem.tads);
 *  - Open files: each session's file table (MonSession.open_files; file number = slot + 100B,
 *    mon_file_table.h FILE_NUMBER_MIN);
 *  - Reservations: the reserved devices (MonSystem.reservations, by device number);
 *  - Tasks (sintranx's own): every entry of the task list (system/tasks.h sx_tasks_copy) - id,
 *    group, log-in session, name, owner, what;
 *  - Kernel (sintranx's own): the kernel thread's counters (kernel.h): calls run, news given;
 *  - XMSG ports: the open ports of the XMSG kernel (mon_xmsg_port_owner) and the XROUT names
 *    each holds (mon_xmsg_xrout_names).
 * Every record is copied out on the kernel thread (kernel.h sx_kernel_call), which owns them.
 *
 * Threads: the program's own thread for the window; the records are read on the kernel thread.
 */
#ifndef INSPECTOR_H
#define INSPECTOR_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"
#include "tasks.h"

/**
 * @brief Give the Inspector sintranx's task list (system/tasks.h), shown as the group "Tasks".
 *        Call once at start-up, before the tool or the MCP tool `inspect` runs; NULL: the group
 *        is empty.
 * @param tasks The list; must outlive every read.
 */
void sx_inspect_set_tasks(SxTasks *tasks);

#define SX_INSPECT_ROW_MAX 128 /* one row of a group */

/** @brief How many groups there are. */
size_t sx_inspect_group_count(void);

/**
 * @brief A group's name ("Sessions", "Programs", ...).
 * @param i The group, 0 to sx_inspect_group_count() - 1.
 * @return The name; NULL for a number out of range.
 */
const char *sx_inspect_group_name(size_t i);

/**
 * @brief A group's heading, lined up with its rows.
 * @param group The group.
 * @param out Gets the heading ("" for a group out of range).
 * @param n Room in out.
 */
void sx_inspect_heading(size_t group, char *out, size_t n);

/**
 * @brief A group's rows, one a record, read on the kernel thread.
 * @param r The runner (its kernel thread reads the records).
 * @param group The group.
 * @param rows Gets the rows.
 * @param max Room in rows.
 * @return How many rows; 0 when r is NULL, the group is out of range or the kernel did not run
 *         the read.
 */
size_t sx_inspect_rows(SxRunner *r, size_t group, char rows[][SX_INSPECT_ROW_MAX], size_t max);

/**
 * @brief One record as the lines of its box: "Field: value" for each field of the group, the
 *        value taken from the record's row (sx_inspect_rows) by the field's width, spaces after
 *        it taken off.
 * @param group The group.
 * @param row   A row of that group.
 * @param lines Gets the lines.
 * @param max   Room in lines.
 * @return How many lines (the group's field count, at most max); 0 for a group out of range.
 */
size_t sx_inspect_box(size_t group, const char *row, char lines[][SX_INSPECT_ROW_MAX], size_t max);

/**
 * @brief A group as text, for the MCP tool `inspect`: the group's name, its heading, then its
 *        rows, a line each ("(none)" when there are no records). The group is named case not
 *        counted; an empty or NULL name gives every group, one after the other.
 * @param r The runner.
 * @param group The group's name, or NULL / "" for all.
 * @param out Gets the text, or why there is none (a group of that name does not exist).
 * @param n Room in out.
 * @return 0, or -1 with out saying why.
 */
int sx_inspect_text(SxRunner *r, const char *group, char *out, size_t n);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Inspector"; the host
 *        given to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_inspector_program(void);

#endif /* INSPECTOR_H */
