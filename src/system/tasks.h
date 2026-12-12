/*
 * tasks.h - the list of everything that runs in sintranx, shown by the task manager window.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each part of sintranx that runs adds itself when it starts and removes itself when it ends.
 * Entries are in three groups (owner idea, 2026-12-01, src/docs/PLAN.md):
 *   - user: a terminal and what runs in it, with the user it belongs to;
 *   - RT: RT programs;
 *   - service: the services sintranx starts at boot or by hand (services/services.h);
 *   - system: parts no user started (the kernel thread, the file system, COSMOS, XMSG ...).
 * Only parts that really run are listed; a group with nothing in it says so.
 *
 * Threads: any thread may add, change or remove entries; the UI thread formats the list. One
 * mutex inside guards every field; it is the only lock.
 */
#ifndef SX_TASKS_H
#define SX_TASKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "session.h"

#define SX_TASKS_MAX      128
#define SX_TASK_NAME_MAX  32
#define SX_TASK_OWNER_MAX 16
#define SX_TASK_WHAT_MAX  96

typedef enum
{
    SX_TASK_USER = 0,
    SX_TASK_RT,
    SX_TASK_SERVICE, /* services (services/services.h), listed also while stopped */
    SX_TASK_SYSTEM,
    SX_TASK_GROUPS
} SxTaskGroup;

/* Opaque: only tasks.c sees the fields. */
typedef struct SxTasks SxTasks;

/**
 * @brief Make an empty task list.
 * @param logins The log-in sessions its lines belong to; must outlive the list. NULL: only
 *               lines of session 0 can be added.
 * @return The list, or NULL when memory or the mutex could not be had.
 */
SxTasks *sx_tasks_create(SxLogins *logins);

/**
 * @brief Free a task list. No other thread may use it any more.
 * @param t The list; NULL does nothing.
 */
void sx_tasks_destroy(SxTasks *t);

/**
 * @brief Add an entry.
 * @param t     The list.
 * @param group Its group.
 * @param name  What it is ("Terminal 1", "File system"); cut to SX_TASK_NAME_MAX.
 * @param owner The user it runs for; "" for system parts. Cut to SX_TASK_OWNER_MAX.
 * @param what  What it is doing ("shell", a program name); cut to SX_TASK_WHAT_MAX.
 * @param login The log-in session it belongs to; 0 for system parts and RT programs.
 * @return The entry's id (above 0, never reused); -1 when the list is full, the session is not
 *         open (session.h), or an argument is bad.
 */
int sx_tasks_add(SxTasks *t, SxTaskGroup group, const char *name, const char *owner,
                 const char *what, uint32_t login);

/**
 * @brief Change what an entry is doing.
 * @param t    The list.
 * @param id   The entry.
 * @param what The new text.
 * @return 0, or -1 when there is no such entry or an argument is bad.
 */
int sx_tasks_set_what(SxTasks *t, int id, const char *what);

/**
 * @brief Remove an entry.
 * @param t  The list.
 * @param id The entry.
 * @return 0, or -1 when there is no such entry.
 */
int sx_tasks_remove(SxTasks *t, int id);

/**
 * @brief How many entries a group has.
 * @param t     The list.
 * @param group The group.
 * @return The count; 0 for a bad argument.
 */
size_t sx_tasks_count(SxTasks *t, SxTaskGroup group);

/* sx_tasks_format: the lines of every session. */
#define SX_TASKS_ALL_SESSIONS UINT32_MAX

/**
 * @brief Write the list as text rows for the task manager window: per group a heading, then
 *        one row per entry in the order added (name, owner, what), or "  (none)".
 * @param t    The list.
 * @param login The log-in session whose user programs are shown, or SX_TASKS_ALL_SESSIONS.
 * @param user  The user whose RT programs are shown; not used for all sessions.
 * @param out  Receives rows x cols characters, blank-filled, no NULs.
 * @param rows Rows in out.
 * @param cols Columns in out.
 * @return Rows used (at most rows; what does not fit is left out), or -1 for a bad argument.
 */
int sx_tasks_format(SxTasks *t, uint32_t login, const char *user, char *out, size_t rows,
                    size_t cols);

/**
 * @brief sx_tasks_format, and for each row written the id of the entry it shows (every row of
 *        an entry whose what goes on in more rows), 0 for a heading, an empty or a "(none)" row:
 *        the task manager finds the entry under a click with it (PLAN O4).
 * @param t     The list.
 * @param login As sx_tasks_format.
 * @param user  As sx_tasks_format.
 * @param out   As sx_tasks_format.
 * @param ids   Receives rows ids; NULL: none written.
 * @param rows  Rows in out and ids.
 * @param cols  Columns in out.
 * @return As sx_tasks_format.
 */
int sx_tasks_format_ids(SxTasks *t, uint32_t login, const char *user, char *out, int *ids,
                        size_t rows, size_t cols);

/** @brief One entry of the list as sx_tasks_copy gives it. */
typedef struct
{
    int id;
    SxTaskGroup group;
    uint32_t login; /* the log-in session of a user program, 0 for the other groups */
    char name[SX_TASK_NAME_MAX + 1];
    char owner[SX_TASK_OWNER_MAX + 1];
    char what[SX_TASK_WHAT_MAX + 1];
} SxTaskInfo;

/**
 * @brief Copy the entries out, in the order added, every group and every session (the
 *        Inspector, PLAN O10, shows them as records).
 * @param t   The list.
 * @param out Gets the entries.
 * @param max Room in out.
 * @return How many were copied (at most max); 0 for a bad argument.
 */
size_t sx_tasks_copy(SxTasks *t, SxTaskInfo *out, size_t max);

/**
 * @brief A group's title as the task manager prints it ("User programs", ...).
 * @param group The group.
 * @return The title; "" for a group out of range.
 */
const char *sx_tasks_group_title(SxTaskGroup group);

#endif
