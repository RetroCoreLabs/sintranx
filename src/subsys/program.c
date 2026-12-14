/*
 * program.c - starting, stopping and ending a program (see program.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "program.h"

#include <stdio.h>
#include <string.h>

#include "subsys_internal.h"
#include "sx_host.h"

void sx_subsystems_set_procs(SxSubsystems *ss, SxProcTable *t)
{
    if (ss != NULL)
    {
        ss->procs = t;
    }
}

void sx_program_wake_window(SxProgram *p)
{
    sx_win_wake(sx_procs_win(p->procs), p->number);
}

/* The last part of a path: what a program is called. */
static const char *base_name(const char *path)
{
    return sx_path_base(path); /* '\' too on Windows: ndmonlib's paths (sx_host.h) */
}

/* The program of a number, or NULL. Caller holds the lock. */
static Running *find(const SxSubsystems *ss, uint32_t number)
{
    Running *r = ss->first;
    while (r != NULL && r->p.number != number)
    {
        r = r->next;
    }
    return r;
}

/* ---- the machine ---- */

/* A free place of the program's machine, -1 none. Caller holds the lock. */
static int free_place(const SxSubsystems *ss, const Running *r)
{
    for (unsigned i = 0; i < r->sub->places; i++)
    {
        if (ss->entries[r->entry].places[i] == NULL)
        {
            return (int)i;
        }
    }
    return -1;
}

/* Say once that the program waits, in its record and on its terminal. Caller holds the lock. */
static void say_waiting(SxSubsystems *ss, const Running *r)
{
    /* Two file names of up to 1023 bytes (SxProgram.path) and the text, so the line is never cut
     * (BUGS S91, GCC -O3 -Werror=format-truncation). */
    char line[2 * 1024 + 96];
    char what[SX_TASK_WHAT_MAX + 1];
    (void)snprintf(what, sizeof what, "waits for %s", r->sub->name);
    (void)sx_proc_set_state(ss->procs, r->p.number, SX_PROC_WAITING, what);
    if (r->sub->places == 1)
    {
        (void)snprintf(line, sizeof line,
                       "%s: waiting for the %s machine; %s is running on it\r\n",
                       base_name(r->p.path), r->sub->name,
                       base_name(ss->entries[r->entry].places[0]->p.path));
    }
    else
    {
        (void)snprintf(line, sizeof line, "%s: waiting for an %s machine; all %u are in use\r\n",
                       base_name(r->p.path), r->sub->name, r->sub->places);
    }
    if (r->where.say != NULL)
    {
        r->where.say(r->where.host, line);
    }
}

/* Take a place, waiting until one is free; the terminal is told once who has it. Returns false
 * when the program is to end while it waits. */
static bool take_place(SxSubsystems *ss, Running *r)
{
    bool told = false;
    SDL_LockMutex(ss->lock);
    int place = free_place(ss, r);
    while (place < 0 && r->sub->places > 0 && __atomic_load_n(&r->p.stop, __ATOMIC_ACQUIRE) == 0)
    {
        if (!told)
        {
            told = true;
            say_waiting(ss, r);
        }
        SDL_WaitCondition(ss->changed, ss->lock);
        place = free_place(ss, r);
    }
    const bool got = (__atomic_load_n(&r->p.stop, __ATOMIC_ACQUIRE) == 0);
    if (got && place >= 0)
    {
        ss->entries[r->entry].places[place] = r;
        r->p.place = (unsigned)place;
    }
    SDL_UnlockMutex(ss->lock);
    return got;
}

static void leave_place(SxSubsystems *ss, const Running *r)
{
    if (r->sub->places == 0)
    {
        return;
    }
    SDL_LockMutex(ss->lock);
    ss->entries[r->entry].places[r->p.place] = NULL;
    SDL_BroadcastCondition(ss->changed);
    SDL_UnlockMutex(ss->lock);
}

/* ---- the program's thread ---- */

static int SDLCALL program_thread(void *arg)
{
    Running *r = arg;
    SxSubsystems *ss = r->ss;
    if (take_place(ss, r))
    {
        (void)sx_proc_set_state(ss->procs, r->p.number, SX_PROC_RUNNING, r->p.what);
        r->end = r->sub->run(r->state, &r->p, r->msg, sizeof r->msg);
        leave_place(ss, r);
    }
    else
    {
        r->end = SX_END_ABORTED;
        (void)snprintf(r->msg, sizeof r->msg, "aborted");
        if (r->sub->not_run != NULL)
        {
            r->sub->not_run(r->state, &r->p);
        }
    }
    SDL_LockMutex(ss->lock);
    r->finished = true;
    SDL_UnlockMutex(ss->lock);
    return 0;
}

/* ---- start ---- */

/* The entry of the subsystem that runs a file, -1 none. */
static int entry_for(const SxSubsystems *ss, const char *path)
{
    const SxSubsystem *sub = sx_subsystems_for(ss, path, NULL);
    for (size_t i = 0; sub != NULL && i < ss->count; i++)
    {
        if (ss->entries[i].sub == sub)
        {
            return (int)i;
        }
    }
    return -1;
}

/* The entry of the subsystem of a machine, -1 none. */
static int entry_for_machine(const SxSubsystems *ss, SxMachine machine)
{
    for (size_t i = 0; i < ss->count; i++)
    {
        if (ss->entries[i].sub->machine == machine)
        {
            return (int)i;
        }
    }
    return -1;
}

static Running *new_running(SxSubsystems *ss, const SxProgramWhere *where, const char *path,
                            const char *args, char *why, size_t whyn)
{
    /* A reentrant subsystem has no file to claim: its segment holds ND-100 pages (ndmonlib
     * mon_nd100_reentrant_enter), so the ND-100 subsystem runs it. */
    const int entry = (where->reentrant || where->binary) ? entry_for_machine(ss, SX_MACHINE_ND100)
                                                          : entry_for(ss, path);
    if (entry < 0)
    {
        (void)snprintf(why, whyn, "%s: not a program", path);
        return NULL;
    }
    Running *r = SDL_calloc(1, sizeof *r);
    if (r == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    if (strlen(path) >= sizeof r->p.path || strlen(args) >= sizeof r->p.args)
    {
        (void)snprintf(why, whyn, "%s: the name or its parameters are too long", path);
        SDL_free(r);
        return NULL;
    }
    (void)snprintf(r->p.path, sizeof r->p.path, "%s", path);
    (void)snprintf(r->p.args, sizeof r->p.args, "%s", args);
    r->p.kernel = ss->kernel;
    r->p.procs = ss->procs;
    r->p.mon = where->mon;
    (void)snprintf(r->p.user, sizeof r->p.user, "%s", where->user);
    r->p.session = where->session;
    r->p.reentrant = where->reentrant;
    r->p.reentrant_segment = where->reentrant_segment;
    r->p.reentrant_start = where->reentrant_start;
    r->p.binary = where->binary;
    r->p.binary_start = where->binary_start;
    r->ss = ss;
    r->where = *where;
    r->entry = (size_t)entry;
    r->sub = ss->entries[entry].sub;
    r->state = ss->entries[entry].state;
    (void)snprintf(r->p.name, sizeof r->p.name, "%s", base_name(path));
    (void)snprintf(r->p.what, sizeof r->p.what, "%s program", r->sub->name);
    if (r->sub->prepare != NULL && r->sub->prepare(r->state, &r->p, why, whyn) != 0)
    {
        SDL_free(r);
        return NULL;
    }
    return r;
}

/* Make the record. Returns false when refused (why says why). */
static bool make_record(Running *r, char *why, size_t whyn)
{
    const SxProcStart start = {.name = r->p.name,
                               .user = r->where.user,
                               .what = r->p.what,
                               .machine = r->sub->machine,
                               .session = r->where.session,
                               .terminal = r->where.terminal,
                               .memory_size = r->p.memory_size};
    r->p.number = sx_proc_start(r->p.procs, &start);
    if (r->p.number == 0)
    {
        (void)snprintf(why, whyn,
                       sx_login_open(sx_procs_logins(r->p.procs), start.session)
                           ? "%s: no room for another running program"
                           : "%s: the log-in session is ended",
                       start.name);
    }
    return r->p.number != 0;
}

static void free_running(Running *r)
{
    if (r->sub->release != NULL)
    {
        r->sub->release(&r->p);
    }
    SDL_free(r);
}

/* Take the program out of the list, tell its starter, end its record and free it. Its thread is
 * finished, or was never made. */
static void end_program(SxSubsystems *ss, Running *r)
{
    SDL_LockMutex(ss->lock);
    Running **link = &ss->first;
    while (*link != r)
    {
        link = &(*link)->next;
    }
    *link = r->next;
    SDL_UnlockMutex(ss->lock);
    if (r->where.known != NULL)
    {
        r->where.known(r->where.host, NULL);
    }
    (void)sx_proc_end(ss->procs, r->p.number); /* ended only here, so it is there */
    free_running(r);
}

uint32_t sx_program_start(SxSubsystems *ss, const SxProgramWhere *where, const char *path,
                          const char *args, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return 0;
    }
    why[0] = '\0';
    if (ss == NULL || where == NULL || where->user == NULL || path == NULL || args == NULL ||
        ss->procs == NULL)
    {
        (void)snprintf(why, whyn, "bad argument, or no process table");
        return 0;
    }
    Running *r = new_running(ss, where, path, args, why, whyn);
    if (r == NULL)
    {
        return 0;
    }
    if (!make_record(r, why, whyn))
    {
        free_running(r);
        return 0;
    }
    r->where.user = NULL; /* the record has it; the caller's text need not stay */
    const uint32_t number = r->p.number;
    SDL_LockMutex(ss->lock);
    r->next = ss->first;
    ss->first = r;
    SDL_UnlockMutex(ss->lock);
    if (where->known != NULL)
    {
        where->known(where->host, &r->p);
    }
    if (r->p.on_desktop)
    {
        (void)sx_proc_set_state(ss->procs, number, SX_PROC_RUNNING, r->p.what);
        return number;
    }
    SDL_LockMutex(ss->lock); /* finished is set under it, so never before thread is set */
    r->thread = SDL_CreateThread(program_thread, "program", r);
    SDL_UnlockMutex(ss->lock);
    if (r->thread == NULL)
    {
        (void)snprintf(why, whyn, "%s: no thread for it", base_name(path));
        end_program(ss, r);
        return 0;
    }
    return number;
}

/* ---- wait, stop, look ---- */

SxProgramEnd sx_program_wait(SxSubsystems *ss, uint32_t number, char *msg, size_t msgn)
{
    if (ss == NULL || msg == NULL || msgn == 0)
    {
        return SX_END_NOT_LOADED;
    }
    msg[0] = '\0';
    SDL_LockMutex(ss->lock);
    Running *r = find(ss, number);
    SDL_UnlockMutex(ss->lock);
    if (r == NULL || !r->where.waits || r->thread == NULL)
    {
        (void)snprintf(msg, msgn, "no such program");
        return SX_END_NOT_LOADED;
    }
    SDL_WaitThread(r->thread, NULL);
    const SxProgramEnd end = r->end;
    (void)snprintf(msg, msgn, "%s", (end == SX_END_ENDED) ? "" : r->msg);
    end_program(ss, r);
    return end;
}

int sx_program_stop(SxSubsystems *ss, uint32_t number)
{
    if (ss == NULL)
    {
        return -1;
    }
    SDL_LockMutex(ss->lock);
    Running *r = find(ss, number);
    if (r != NULL)
    {
        __atomic_store_n(&r->p.stop, 1, __ATOMIC_RELEASE);
        (void)sx_proc_set_state(ss->procs, number, SX_PROC_STOPPING, "stopping");
        SDL_BroadcastCondition(ss->changed); /* it may wait for its machine */
        if (r->where.wake != NULL)
        {
            r->where.wake(r->where.host);
        }
        r->sub->stop(&r->p);
    }
    SDL_UnlockMutex(ss->lock);
    return (r != NULL) ? 0 : -1;
}

int sx_program_closed(SxSubsystems *ss, uint32_t number)
{
    if (ss == NULL)
    {
        return -1;
    }
    SDL_LockMutex(ss->lock);
    Running *r = find(ss, number);
    SDL_UnlockMutex(ss->lock);
    if (r == NULL || !r->p.on_desktop)
    {
        return -1;
    }
    end_program(ss, r);
    return 0;
}

const SxProgram *sx_program_look(SxSubsystems *ss, uint32_t number, const SxSubsystem **sub)
{
    if (ss == NULL)
    {
        return NULL;
    }
    SDL_LockMutex(ss->lock);
    const Running *r = find(ss, number);
    SDL_UnlockMutex(ss->lock);
    if (r == NULL)
    {
        return NULL;
    }
    if (sub != NULL)
    {
        *sub = r->sub;
    }
    return &r->p;
}

bool sx_program_stopping(SxSubsystems *ss, uint32_t number)
{
    if (ss == NULL)
    {
        return false;
    }
    SDL_LockMutex(ss->lock);
    const Running *r = find(ss, number);
    const bool stopping = (r != NULL) && (__atomic_load_n(&r->p.stop, __ATOMIC_ACQUIRE) != 0);
    SDL_UnlockMutex(ss->lock);
    return stopping;
}

bool sx_program_running(SxSubsystems *ss, uint32_t number)
{
    if (ss == NULL)
    {
        return false;
    }
    SDL_LockMutex(ss->lock);
    const Running *r = find(ss, number);
    const bool running = (r != NULL) && !r->finished;
    SDL_UnlockMutex(ss->lock);
    return running;
}

/* What a program of this state does. Caller holds the lock. */
static const char *doing_text(const Running *r, SxProcState state, char *buf, size_t size)
{
    switch (state)
    {
    case SX_PROC_STARTING:
        return "starting";
    case SX_PROC_STOPPING:
        return "stopping";
    case SX_PROC_WAITING:
        (void)snprintf(buf, size, "waiting for %s %s machine",
                       (r->sub->places == 1) ? "the" : "an", r->sub->name);
        return buf;
    default:
        break;
    }
    if (r->where.reads != NULL && r->where.reads(r->where.host))
    {
        return "reading the keyboard";
    }
    return sx_win_waiting(sx_procs_win(r->p.procs), r->p.number) ? "waiting for a window event"
                                                                 : "running";
}

void sx_program_doing(SxSubsystems *ss, uint32_t number, char *out, size_t size)
{
    if (out == NULL || size == 0)
    {
        return;
    }
    out[0] = '\0';
    SxProcInfo info;
    if (ss == NULL || sx_proc_info(ss->procs, number, &info) != 0)
    {
        return;
    }
    SDL_LockMutex(ss->lock);
    const Running *r = find(ss, number);
    if (r != NULL)
    {
        char buf[64];
        (void)snprintf(out, size, "%s", doing_text(r, info.state, buf, sizeof buf));
    }
    SDL_UnlockMutex(ss->lock);
}

void sx_programs_reap(SxSubsystems *ss, bool all)
{
    if (ss == NULL)
    {
        return;
    }
    for (;;)
    {
        SDL_LockMutex(ss->lock);
        Running *r = ss->first;
        while (r != NULL && (r->where.waits || r->p.on_desktop || !(all || r->finished)))
        {
            r = r->next;
        }
        const uint32_t number = (r != NULL) ? r->p.number : 0;
        SDL_UnlockMutex(ss->lock);
        if (r == NULL)
        {
            return;
        }
        (void)sx_program_stop(ss, number); /* a finished one: nothing happens */
        SDL_WaitThread(r->thread, NULL);
        end_program(ss, r);
    }
}
