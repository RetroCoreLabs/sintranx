/*
 * proc.c - the process record (see proc.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "proc.h"

#include <stdio.h>

typedef struct
{
    SxProcRelease fn;
    void *context;
} Release;

typedef struct Proc
{
    struct Proc *next;
    SxProcInfo info;
    Release releases[SX_PROC_RELEASE_MAX]; /* in the order added */
    size_t release_count;
    uint8_t *memory; /* NULL: none */
    SxWinNativeMemory native;
    SxWinMemory mem;
} Proc;

struct SxProcTable
{
    SxWinService *w;
    SxTasks *tasks;
    SxLogins *logins;
    SDL_Mutex *lock; /* guards the fields below and the records in the list */
    Proc *first;
    size_t count;
    uint32_t next_number; /* 0: used up */
};

SxProcTable *sx_procs_create(SxWinService *w, SxTasks *tasks, SxLogins *logins)
{
    if (w == NULL || tasks == NULL)
    {
        return NULL;
    }
    SxProcTable *t = SDL_calloc(1, sizeof *t);
    if (t == NULL)
    {
        return NULL;
    }
    t->lock = SDL_CreateMutex();
    if (t->lock == NULL)
    {
        SDL_free(t);
        return NULL;
    }
    t->w = w;
    t->tasks = tasks;
    t->logins = logins;
    t->next_number = 1;
    return t;
}

/* Release all a record holds and free it. The record is no longer in the table, so this runs
 * once for it, with no lock held. */
static void release_all(SxProcTable *t, Proc *p)
{
    for (size_t i = p->release_count; i > 0; i--)
    {
        p->releases[i - 1].fn(p->releases[i - 1].context);
    }
    sx_win_release_owner(t->w, p->info.number);
    (void)sx_tasks_remove(t->tasks, p->info.task_id); /* -1 when it had no line: nothing to do */
    sx_login_give(t->logins, p->info.session);
    SDL_free(p->memory);
    SDL_free(p);
}

void sx_procs_destroy(SxProcTable *t)
{
    if (t == NULL)
    {
        return;
    }
    while (t->first != NULL)
    {
        (void)sx_proc_end(t, t->first->info.number); /* it is the first in the list */
    }
    SDL_DestroyMutex(t->lock);
    SDL_free(t);
}

SxWinService *sx_procs_win(SxProcTable *t)
{
    return (t != NULL) ? t->w : NULL; /* set once, at the table's start */
}

SxLogins *sx_procs_logins(SxProcTable *t)
{
    return (t != NULL) ? t->logins : NULL; /* set once, at the table's start */
}

/* The programs of a session, 0 too. */
static size_t list_of(SxProcTable *t, uint32_t session, uint32_t *out, size_t max)
{
    size_t n = 0;
    SDL_LockMutex(t->lock);
    for (const Proc *p = t->first; p != NULL; p = p->next)
    {
        if (p->info.session == session)
        {
            if (n < max && out != NULL)
            {
                out[n] = p->info.number;
            }
            n++;
        }
    }
    SDL_UnlockMutex(t->lock);
    return n;
}

size_t sx_procs_of(SxProcTable *t, uint32_t session, uint32_t *out, size_t max)
{
    return (t == NULL || session == 0) ? 0 : list_of(t, session, out, max);
}

size_t sx_procs_system(SxProcTable *t, uint32_t *out, size_t max)
{
    return (t == NULL) ? 0 : list_of(t, 0, out, max);
}

size_t sx_procs_count(SxProcTable *t)
{
    if (t == NULL)
    {
        return 0;
    }
    SDL_LockMutex(t->lock);
    const size_t n = t->count;
    SDL_UnlockMutex(t->lock);
    return n;
}

/* The record of a number, or NULL. Caller holds the lock. */
static Proc *find(const SxProcTable *t, uint32_t number)
{
    Proc *p = t->first;
    while (p != NULL && p->info.number != number)
    {
        p = p->next;
    }
    return p;
}

/* The next number, 0 when they are used up: UINT32_MAX is the last, then the count is 0. */
static uint32_t take_number(SxProcTable *t)
{
    SDL_LockMutex(t->lock);
    const uint32_t n = t->next_number;
    if (n != 0)
    {
        t->next_number = n + 1u;
    }
    SDL_UnlockMutex(t->lock);
    return n;
}

static Proc *new_record(const SxProcStart *s)
{
    Proc *p = SDL_calloc(1, sizeof *p);
    if (p == NULL)
    {
        return NULL;
    }
    if (s->memory_size > 0)
    {
        p->memory = SDL_calloc(1, s->memory_size);
        if (p->memory == NULL)
        {
            SDL_free(p);
            return NULL;
        }
        p->native.base = p->memory;
        p->native.size = s->memory_size;
        p->mem = sx_win_native_memory(&p->native);
    }
    (void)snprintf(p->info.name, sizeof p->info.name, "%s", s->name);
    (void)snprintf(p->info.user, sizeof p->info.user, "%s", s->user);
    p->info.machine = s->machine;
    p->info.session = s->session;
    p->info.terminal = s->terminal;
    if (!SDL_GetCurrentTime(&p->info.started))
    {
        p->info.started = 0;
    }
    return p;
}

uint32_t sx_proc_start(SxProcTable *t, const SxProcStart *s)
{
    if (t == NULL || s == NULL || s->name == NULL || s->user == NULL || s->what == NULL ||
        (int)s->machine < 0 || s->machine > SX_MACHINE_NATIVE)
    {
        return 0;
    }
    if (sx_login_take(t->logins, s->session) != 0)
    {
        return 0;
    }
    Proc *p = new_record(s);
    if (p == NULL)
    {
        sx_login_give(t->logins, s->session);
        return 0;
    }
    const uint32_t number = take_number(t);
    if (number == 0 || sx_win_add_program(t->w, number) != SX_WIN_OK)
    {
        sx_login_give(t->logins, s->session);
        SDL_free(p->memory);
        SDL_free(p);
        return 0;
    }
    p->info.number = number;
    p->info.task_id = sx_tasks_add(t->tasks, SX_TASK_USER, s->name, s->user, s->what,
                                   s->session);
    SDL_LockMutex(t->lock);
    p->next = t->first;
    t->first = p;
    t->count++;
    SDL_UnlockMutex(t->lock);
    return number;
}

const SxWinMemory *sx_proc_memory(SxProcTable *t, uint32_t number, uint8_t **base)
{
    if (t == NULL)
    {
        return NULL;
    }
    SDL_LockMutex(t->lock);
    const Proc *p = find(t, number);
    const SxWinMemory *mem = (p != NULL && p->memory != NULL) ? &p->mem : NULL;
    if (mem != NULL && base != NULL)
    {
        *base = p->memory;
    }
    SDL_UnlockMutex(t->lock);
    return mem;
}

int sx_proc_add_release(SxProcTable *t, uint32_t number, SxProcRelease fn, void *context)
{
    if (t == NULL || fn == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    Proc *p = find(t, number);
    const bool ok = (p != NULL) && (p->release_count < SX_PROC_RELEASE_MAX);
    if (ok)
    {
        p->releases[p->release_count].fn = fn;
        p->releases[p->release_count].context = context;
        p->release_count++;
    }
    SDL_UnlockMutex(t->lock);
    return ok ? 0 : -1;
}

int sx_proc_info(SxProcTable *t, uint32_t number, SxProcInfo *out)
{
    if (t == NULL || out == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    const Proc *p = find(t, number);
    if (p != NULL)
    {
        *out = p->info;
    }
    SDL_UnlockMutex(t->lock);
    return (p != NULL) ? 0 : -1;
}

int sx_proc_set_state(SxProcTable *t, uint32_t number, SxProcState state, const char *what)
{
    if (t == NULL || what == NULL || (int)state < 0 || state > SX_PROC_STOPPING)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    Proc *p = find(t, number);
    const bool ok = (p != NULL) && (p->info.state != SX_PROC_STOPPING);
    if (ok)
    {
        p->info.state = state;
        (void)sx_tasks_set_what(t->tasks, p->info.task_id, what); /* -1: it has no line */
    }
    SDL_UnlockMutex(t->lock);
    return ok ? 0 : -1;
}

int sx_proc_stop(SxProcTable *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    const bool found = find(t, number) != NULL;
    SDL_UnlockMutex(t->lock);
    if (!found)
    {
        return -1;
    }
    /* Released, not only woken: a wake is used up by one wait, and a program that then made
     * another call would go on. The number is never given again, so nothing else can be hit. */
    sx_win_release_owner(t->w, number);
    return 0;
}

int sx_proc_end(SxProcTable *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    Proc **link = &t->first;
    while (*link != NULL && (*link)->info.number != number)
    {
        link = &(*link)->next;
    }
    Proc *p = *link;
    if (p != NULL)
    {
        *link = p->next;
        t->count--;
    }
    SDL_UnlockMutex(t->lock);
    if (p == NULL)
    {
        return -1;
    }
    release_all(t, p);
    return 0;
}
