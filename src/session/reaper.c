/*
 * reaper.c - ends things that may take long to end (see reaper.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "reaper.h"

#include <SDL3/SDL.h>

struct SxReaper
{
    SDL_Mutex *lock;
    SDL_Condition *ended;
    size_t running;
};

typedef struct
{
    SxReaper *r;
    void (*fn)(void *arg);
    void *arg;
} Job;

SxReaper *sx_reaper_create(void)
{
    SxReaper *r = SDL_calloc(1, sizeof *r);
    if (r == NULL)
    {
        return NULL;
    }
    r->lock = SDL_CreateMutex();
    r->ended = SDL_CreateCondition();
    if (r->lock == NULL || r->ended == NULL)
    {
        sx_reaper_destroy(r);
        return NULL;
    }
    return r;
}

void sx_reaper_destroy(SxReaper *r)
{
    if (r == NULL)
    {
        return;
    }
    if (r->lock != NULL && r->ended != NULL)
    {
        (void)sx_reaper_wait(r, -1);
    }
    SDL_DestroyCondition(r->ended);
    SDL_DestroyMutex(r->lock);
    SDL_free(r);
}

static int SDLCALL job_thread(void *arg)
{
    Job *j = arg;
    SxReaper *r = j->r;
    j->fn(j->arg);
    SDL_free(j);
    SDL_LockMutex(r->lock);
    r->running--;
    SDL_BroadcastCondition(r->ended);
    SDL_UnlockMutex(r->lock); /* the last use of r: a waiter needs the lock to go on */
    return 0;
}

void sx_reaper_add(SxReaper *r, void (*fn)(void *arg), void *arg)
{
    if (fn == NULL)
    {
        return;
    }
    Job *j = (r != NULL) ? SDL_malloc(sizeof *j) : NULL;
    if (j == NULL)
    {
        fn(arg);
        return;
    }
    *j = (Job){r, fn, arg};
    SDL_LockMutex(r->lock);
    r->running++;
    SDL_UnlockMutex(r->lock);
    SDL_Thread *t = SDL_CreateThread(job_thread, "reaper", j);
    if (t == NULL)
    {
        (void)job_thread(j);
        return;
    }
    SDL_DetachThread(t);
}

size_t sx_reaper_wait(SxReaper *r, int32_t timeout_ms)
{
    if (r == NULL)
    {
        return 0;
    }
    const Uint64 end = SDL_GetTicks() + (Uint64)((timeout_ms > 0) ? timeout_ms : 0);
    SDL_LockMutex(r->lock);
    while (r->running > 0)
    {
        const Uint64 now = SDL_GetTicks();
        if (timeout_ms < 0)
        {
            SDL_WaitCondition(r->ended, r->lock);
        }
        else if (now >= end ||
                 !SDL_WaitConditionTimeout(r->ended, r->lock, (Sint32)(end - now)))
        {
            break;
        }
    }
    const size_t left = r->running;
    SDL_UnlockMutex(r->lock);
    return left;
}
