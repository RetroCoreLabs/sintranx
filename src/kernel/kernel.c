/*
 * kernel.c - the sintranx kernel thread (see kernel.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each waiting caller owns one request on its own stack and links it into the queue; the
 * queue therefore never fills and needs no allocation per call. The request lives until the
 * kernel thread marks it done and the caller, woken, takes the result.
 */
#include "kernel.h"

#include <SDL3/SDL.h>

typedef struct Request Request;
struct Request
{
    SxKernelFn fn;
    void *arg;
    int result;
    bool done;
    Request *next;
};

struct SxKernel
{
    SDL_Mutex *lock;
    SDL_Condition *work; /* kernel thread waits here for a request or the stop */
    SDL_Condition *done; /* callers wait here for their request to be run */
    Request *head;       /* oldest request */
    Request *tail;
    bool stopping;
    unsigned long runs;
    SxKernelAfterFn after; /* sx_kernel_set_after: run after every call, on this thread */
    void *after_ctx;
    SxKernelAfterFn more[SX_KERNEL_AFTER_MORE]; /* sx_kernel_add_after, NULL a free place */
    void *more_ctx[SX_KERNEL_AFTER_MORE];
    SDL_ThreadID thread_id;
    SDL_Thread *thread;
};

static int SDLCALL kernel_thread(void *data)
{
    SxKernel *k = data;
    SDL_LockMutex(k->lock);
    k->thread_id = SDL_GetCurrentThreadID();
    for (;;)
    {
        while (k->head == NULL && !k->stopping)
        {
            SDL_WaitCondition(k->work, k->lock);
        }
        if (k->head == NULL)
        {
            break; /* stopping and nothing left to run */
        }
        Request *rq = k->head;
        k->head = rq->next;
        if (k->head == NULL)
        {
            k->tail = NULL;
        }
        SDL_UnlockMutex(k->lock); /* the call runs without the queue lock held */
        const int res = rq->fn(rq->arg);
        SDL_LockMutex(k->lock);
        const SxKernelAfterFn after = k->after;
        void *const after_ctx = k->after_ctx;
        SDL_UnlockMutex(k->lock);
        if (after != NULL)
        {
            after(after_ctx);
        }
        /* The added ones, each looked up again under the lock: one may have taken itself or
         * another away (sx_kernel_remove_after inside a call). */
        for (size_t i = 0; i < SX_KERNEL_AFTER_MORE; i++)
        {
            SDL_LockMutex(k->lock);
            const SxKernelAfterFn more = k->more[i];
            void *const more_ctx = k->more_ctx[i];
            SDL_UnlockMutex(k->lock);
            if (more != NULL)
            {
                more(more_ctx);
            }
        }
        SDL_LockMutex(k->lock);
        rq->result = res;
        rq->done = true;
        k->runs++;
        SDL_BroadcastCondition(k->done);
    }
    SDL_UnlockMutex(k->lock);
    return 0;
}

static void free_parts(SxKernel *k)
{
    SDL_DestroyCondition(k->done);
    SDL_DestroyCondition(k->work);
    SDL_DestroyMutex(k->lock);
    SDL_free(k);
}

SxKernel *sx_kernel_start(void)
{
    SxKernel *k = SDL_calloc(1, sizeof *k);
    if (k == NULL)
    {
        return NULL;
    }
    k->lock = SDL_CreateMutex();
    k->work = SDL_CreateCondition();
    k->done = SDL_CreateCondition();
    if (k->lock == NULL || k->work == NULL || k->done == NULL)
    {
        free_parts(k);
        return NULL;
    }
    k->thread = SDL_CreateThread(kernel_thread, "kernel", k);
    if (k->thread == NULL)
    {
        free_parts(k);
        return NULL;
    }
    return k;
}

void sx_kernel_stop(SxKernel *k)
{
    if (k == NULL)
    {
        return;
    }
    SDL_LockMutex(k->lock);
    k->stopping = true;
    SDL_SignalCondition(k->work);
    SDL_UnlockMutex(k->lock);
    SDL_WaitThread(k->thread, NULL);
    free_parts(k);
}

bool sx_kernel_is_current(const SxKernel *k)
{
    if (k == NULL)
    {
        return false;
    }
    SDL_LockMutex(k->lock);
    const bool cur = (k->thread_id != 0) && (k->thread_id == SDL_GetCurrentThreadID());
    SDL_UnlockMutex(k->lock);
    return cur;
}

int sx_kernel_call(SxKernel *k, SxKernelFn fn, void *arg, int *result)
{
    if (k == NULL || fn == NULL || sx_kernel_is_current(k))
    {
        return -1;
    }
    Request rq = {fn, arg, 0, false, NULL};
    SDL_LockMutex(k->lock);
    if (k->stopping)
    {
        SDL_UnlockMutex(k->lock);
        return -1;
    }
    if (k->tail == NULL)
    {
        k->head = &rq;
    }
    else
    {
        k->tail->next = &rq;
    }
    k->tail = &rq;
    SDL_SignalCondition(k->work);
    while (!rq.done)
    {
        SDL_WaitCondition(k->done, k->lock);
    }
    SDL_UnlockMutex(k->lock);
    if (result != NULL)
    {
        *result = rq.result;
    }
    return 0;
}

unsigned long sx_kernel_calls_run(SxKernel *k)
{
    if (k == NULL)
    {
        return 0;
    }
    SDL_LockMutex(k->lock);
    const unsigned long n = k->runs;
    SDL_UnlockMutex(k->lock);
    return n;
}

void sx_kernel_set_after(SxKernel *k, SxKernelAfterFn fn, void *ctx)
{
    if (k == NULL)
    {
        return;
    }
    SDL_LockMutex(k->lock);
    k->after = fn;
    k->after_ctx = ctx;
    SDL_UnlockMutex(k->lock);
}

int sx_kernel_add_after(SxKernel *k, SxKernelAfterFn fn, void *ctx)
{
    if (k == NULL || fn == NULL)
    {
        return -1;
    }
    int rc = -1;
    SDL_LockMutex(k->lock);
    for (size_t i = 0; i < SX_KERNEL_AFTER_MORE && rc != 0; i++)
    {
        if (k->more[i] == NULL)
        {
            k->more[i] = fn;
            k->more_ctx[i] = ctx;
            rc = 0;
        }
    }
    SDL_UnlockMutex(k->lock);
    return rc;
}

void sx_kernel_remove_after(SxKernel *k, SxKernelAfterFn fn, void *ctx)
{
    if (k == NULL)
    {
        return;
    }
    SDL_LockMutex(k->lock);
    for (size_t i = 0; i < SX_KERNEL_AFTER_MORE; i++)
    {
        if (k->more[i] == fn && k->more_ctx[i] == ctx)
        {
            k->more[i] = NULL;
            k->more_ctx[i] = NULL;
        }
    }
    SDL_UnlockMutex(k->lock);
}
