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
    SxKernelAfterFn clock;  /* sx_kernel_set_clock: run every clock_ms, on this thread */
    void *clock_ctx;
    Uint32 clock_ms;
    Uint64 clock_next_ns; /* SDL_GetTicksNS when the clock is next due */
    Uint64 news;          /* sx_kernel_news: counted, waited for on `done` (sx_kernel_wait_news) */
};

/* With the lock held: the clock's ticks that are due, each run without the lock. A tick missed
 * while a long call ran is made up at once, so the count of ticks follows the time that passed. */
static void run_clock(SxKernel *k)
{
    while (k->clock != NULL && SDL_GetTicksNS() >= k->clock_next_ns)
    {
        const SxKernelAfterFn fn = k->clock;
        void *const ctx = k->clock_ctx;
        k->clock_next_ns += (Uint64)k->clock_ms * SDL_NS_PER_MS;
        SDL_UnlockMutex(k->lock);
        fn(ctx);
        SDL_LockMutex(k->lock);
    }
}

static int SDLCALL kernel_thread(void *data)
{
    SxKernel *k = data;
    SDL_LockMutex(k->lock);
    k->thread_id = SDL_GetCurrentThreadID();
    for (;;)
    {
        run_clock(k);
        while (k->head == NULL && !k->stopping)
        {
            if (k->clock == NULL)
            {
                SDL_WaitCondition(k->work, k->lock);
                continue;
            }
            const Uint64 now = SDL_GetTicksNS();
            const Sint32 wait_ms =
                (k->clock_next_ns > now) ? (Sint32)((k->clock_next_ns - now) / SDL_NS_PER_MS) + 1 : 0;
            (void)SDL_WaitConditionTimeout(k->work, k->lock, wait_ms);
            run_clock(k);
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

void sx_kernel_set_clock(SxKernel *k, SxKernelAfterFn fn, void *ctx, unsigned period_ms)
{
    if (k == NULL)
    {
        return;
    }
    SDL_LockMutex(k->lock);
    k->clock = (period_ms > 0u) ? fn : NULL;
    k->clock_ctx = ctx;
    k->clock_ms = period_ms;
    k->clock_next_ns = SDL_GetTicksNS() + (Uint64)period_ms * SDL_NS_PER_MS;
    SDL_SignalCondition(k->work); /* the thread waits again with the new period */
    SDL_UnlockMutex(k->lock);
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

void sx_kernel_news(SxKernel *k)
{
    if (k == NULL)
    {
        return;
    }
    SDL_LockMutex(k->lock);
    k->news++;
    SDL_BroadcastCondition(k->done);
    SDL_UnlockMutex(k->lock);
}

uint64_t sx_kernel_news_count(SxKernel *k)
{
    if (k == NULL)
    {
        return 0;
    }
    SDL_LockMutex(k->lock);
    const uint64_t n = k->news;
    SDL_UnlockMutex(k->lock);
    return n;
}

uint64_t sx_kernel_wait_news(SxKernel *k, uint64_t seen, uint32_t timeout_ms)
{
    if (k == NULL)
    {
        return seen;
    }
    const Uint64 end = SDL_GetTicks() + timeout_ms;
    SDL_LockMutex(k->lock);
    while (k->news == seen && !k->stopping)
    {
        const Uint64 now = SDL_GetTicks();
        if (now >= end)
        {
            break;
        }
        (void)SDL_WaitConditionTimeout(k->done, k->lock, (Sint32)(end - now));
    }
    const uint64_t n = k->news;
    SDL_UnlockMutex(k->lock);
    return n;
}
