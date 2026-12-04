/*
 * proc.h - the process record: one per running program, owning what the program holds.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-native-apps.md, "What a program owns" and step W3. A record holds the program's
 * number (its owner number in the window call, win/wincall.h), who runs it and on which machine,
 * its line in the task list, its call memory when it is native, and release functions for
 * whatever else it holds. Ending the program releases all of it.
 *
 * Not held here: the open files of ND-100 and ND-500 programs. ndmonlib owns them with the
 * session (MonSession.open_files, mon_file_table.h) and closes them when the program ends.
 *
 * Programs are named by number, never by pointer, so a late call for a program that has ended
 * finds nothing and does nothing.
 *
 * Who calls what, on which thread:
 *   - sx_proc_start: any thread, before the program's own thread runs.
 *   - sx_proc_add_release, sx_proc_info, sx_procs_count: any thread.
 *   - sx_proc_memory: the program's starter; the memory is then the program's own thread's.
 *   - sx_proc_stop: any thread. It does not free the memory and does not wait for anything.
 *   - sx_proc_end: whoever joined the program's thread, after the join (subsys/program.c): the
 *     memory is freed here.
 *   - sx_procs_destroy: after every program's thread has been joined.
 * One lock inside guards the table. It is not held while release functions run, so they may
 * call this table, the window call and the task list.
 */
#ifndef SX_PROC_H
#define SX_PROC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "session.h"
#include "tasks.h"
#include "wincall.h"

#define SX_PROC_NAME_MAX    64
#define SX_PROC_USER_MAX    32
#define SX_PROC_RELEASE_MAX 16 /* release functions of one program */

/* The machine a program runs on. */
typedef enum
{
    SX_MACHINE_ND100 = 0,
    SX_MACHINE_ND500,
    SX_MACHINE_NATIVE,
    SX_MACHINE_SNX /* a WebAssembly module (.snx) on libwasmvm */
} SxMachine;

/* Where a program is between its start and its end; a program that has ended has no record. */
typedef enum
{
    SX_PROC_STARTING = 0,
    SX_PROC_WAITING, /* for its machine */
    SX_PROC_RUNNING,
    SX_PROC_STOPPING /* asked to end */
} SxProcState;

/* Opaque: only proc.c sees the fields. */
typedef struct SxProcTable SxProcTable;

/* What a program is started with. */
typedef struct
{
    const char *name; /* cut to SX_PROC_NAME_MAX, in the task list to SX_TASK_NAME_MAX */
    const char *user; /* cut to SX_PROC_USER_MAX, in the task list to SX_TASK_OWNER_MAX */
    const char *what; /* the task list's text; cut to SX_TASK_WHAT_MAX */
    SxMachine machine;
    uint32_t session;   /* the log-in session (session.h); 0: sintranx itself, RT programs */
    size_t memory_size; /* bytes of call memory, zeroed (native programs); 0: none */
    unsigned terminal;  /* its terminal's number in SINTRAN III; 0: none */
} SxProcStart;

/* A program's record, as a copy. */
typedef struct
{
    uint32_t number;
    char name[SX_PROC_NAME_MAX + 1];
    char user[SX_PROC_USER_MAX + 1];
    SxMachine machine;
    uint32_t session;
    unsigned terminal;
    SDL_Time started; /* SDL_GetCurrentTime: nanoseconds since 1970; 0 when not known */
    int task_id;      /* its line in the task list; -1 when that list was full */
    SxProcState state;
} SxProcInfo;

/** Releases one thing a program holds. Runs on the thread that ends the program. */
typedef void (*SxProcRelease)(void *context);

/**
 * @brief Make an empty process table.
 * @param w The window service; it must outlive the table.
 * @param tasks The task list; it must outlive the table.
 * @param logins The log-in sessions; must outlive the table. NULL: programs of session 0 only.
 * @return The table, or NULL (w or tasks is NULL, out of memory, no lock).
 */
SxProcTable *sx_procs_create(SxWinService *w, SxTasks *tasks, SxLogins *logins);

/**
 * @brief End every program still in the table (sx_proc_end) and free the table. No program's
 *        thread may run any more, and no other thread may use the table.
 * @param t The table; NULL does nothing.
 */
void sx_procs_destroy(SxProcTable *t);

/**
 * @brief Programs in the table; one that is being ended is no longer counted.
 * @param t The table.
 * @return The count; 0 when t is NULL.
 */
size_t sx_procs_count(SxProcTable *t);

/**
 * @brief The window call service the table was made with.
 * @param t The table (NULL: NULL).
 * @return The service.
 */
SxWinService *sx_procs_win(SxProcTable *t);

/** @brief The log-in sessions the table was made with (NULL: NULL). */
SxLogins *sx_procs_logins(SxProcTable *t);

/**
 * @brief The programs of a log-in session, newest first. Session 0 has no list: what runs in it
 *        (RT programs, sintranx's own) is no session's.
 * @param t The table.
 * @param session The session.
 * @param out Gets at most max numbers; may be NULL when max is 0.
 * @param max Room in out.
 * @return How many there are, also when more than max.
 */
size_t sx_procs_of(SxProcTable *t, uint32_t session, uint32_t *out, size_t max);

/**
 * @brief The programs of session 0 (RT programs, sintranx's own), newest first.
 * @param t The table.
 * @param out Gets at most max numbers; may be NULL when max is 0.
 * @param max Room in out.
 * @return How many there are, also when more than max.
 */
size_t sx_procs_system(SxProcTable *t, uint32_t *out, size_t max);

/**
 * @brief Make a program's record, its call memory and its task list line, and make the program
 *        known to the window call.
 * @param t The table.
 * @param s What it is started with; name, user and what may not be NULL.
 * @return The program's number: never 0, never given twice by one table; 0 when refused (bad
 *         argument, the session is unknown or ending, out of memory, no room in the window
 *         call, numbers used up).
 */
uint32_t sx_proc_start(SxProcTable *t, const SxProcStart *s);

/**
 * @brief A native program's call memory, zeroed at the start of the program.
 * @param t The table.
 * @param number The program.
 * @param base Gets the memory itself; may be NULL.
 * @return Access to it for sx_win_mon175 (an address is a byte offset into the memory), valid
 *         until sx_proc_end; NULL when there is no such program or it has no memory.
 */
const SxWinMemory *sx_proc_memory(SxProcTable *t, uint32_t number, uint8_t **base);

/**
 * @brief Add a function that releases something the program holds. It runs exactly once, when
 *        the program ends; the last one added runs first.
 * @param t The table.
 * @param number The program.
 * @param fn The function.
 * @param context Passed to fn.
 * @return 0; -1 when there is no such program (it may have ended), the list is full or an
 *         argument is bad: fn is then never run, and the caller still holds the thing.
 */
int sx_proc_add_release(SxProcTable *t, uint32_t number, SxProcRelease fn, void *context);

/**
 * @brief Copy a program's record.
 * @param t The table.
 * @param number The program.
 * @param out Gets the copy.
 * @return 0; -1 when there is no such program or an argument is bad.
 */
int sx_proc_info(SxProcTable *t, uint32_t number, SxProcInfo *out);

/**
 * @brief Set a program's state and its text in the task list. A program that is stopping stays
 *        so. Any thread.
 * @param t The table.
 * @param number The program.
 * @param state The state.
 * @param what The task list's text; cut to SX_TASK_WHAT_MAX.
 * @return 0; -1 when there is no such program, it is stopping or an argument is bad.
 */
int sx_proc_set_state(SxProcTable *t, uint32_t number, SxProcState state, const char *what);

/**
 * @brief Ask a program to stop: its windows close, its window wait ends, and every later window
 *        call by it answers SX_WIN_WOKEN, so its thread can finish. The record stays until
 *        sx_proc_end. It does not stop an emulated CPU: sx_program_stop (program.h) does.
 * @param t The table.
 * @param number The program.
 * @return 0; -1 when there is no such program.
 */
int sx_proc_stop(SxProcTable *t, uint32_t number);

/**
 * @brief The program has ended, in whatever way: run its release functions, free its windows
 *        and events, take its task list line away and free its memory. The program's own
 *        thread must be finished.
 * @param t The table.
 * @param number The program.
 * @return 0; -1 when there is no such program, or it has been ended already (harmless).
 */
int sx_proc_end(SxProcTable *t, uint32_t number);

#endif /* SX_PROC_H */
