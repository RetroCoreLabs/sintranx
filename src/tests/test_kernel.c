/*
 * test_kernel.c - unit tests for the kernel thread (kernel/kernel.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <SDL3/SDL.h>

#include "kernel.h"
#include "test.h"

#define CALLERS 8
#define CALLS   500

typedef struct
{
    SxKernel *k;
    int counter;        /* touched only on the kernel thread: no lock */
    int busy;           /* 1 while a call runs: two at once would show as 2 */
    int overlap_seen;
    int not_on_kernel;  /* a call that ran on another thread */
    int bad_results;
} Shared;

static Shared g_sh;

static int SDLCALL add_one(void *arg)
{
    Shared *s = arg;
    if (++s->busy != 1)
    {
        s->overlap_seen = 1;
    }
    if (!sx_kernel_is_current(s->k))
    {
        s->not_on_kernel = 1;
    }
    s->counter++;
    const int now = s->counter;
    s->busy--;
    return now;
}

static int SDLCALL caller_thread(void *arg)
{
    Shared *s = arg;
    for (int i = 0; i < CALLS; i++)
    {
        int r = 0;
        if (sx_kernel_call(s->k, add_one, s, &r) != 0 || r <= 0)
        {
            s->bad_results++; /* only read after the threads are joined */
        }
    }
    return 0;
}

static void test_kernel_many_callers_one_at_a_time(void)
{
    SDL_memset(&g_sh, 0, sizeof g_sh);
    g_sh.k = sx_kernel_start();
    CHECK(g_sh.k != NULL);
    SDL_Thread *th[CALLERS];
    for (int i = 0; i < CALLERS; i++)
    {
        th[i] = SDL_CreateThread(caller_thread, "caller", &g_sh);
        CHECK(th[i] != NULL);
    }
    for (int i = 0; i < CALLERS; i++)
    {
        SDL_WaitThread(th[i], NULL);
    }
    CHECK(g_sh.counter == CALLERS * CALLS);
    CHECK(sx_kernel_calls_run(g_sh.k) == (unsigned long)(CALLERS * CALLS));
    CHECK(g_sh.overlap_seen == 0);
    CHECK(g_sh.not_on_kernel == 0);
    CHECK(g_sh.bad_results == 0);
    CHECK(!sx_kernel_is_current(g_sh.k)); /* the test thread is not the kernel */
    sx_kernel_stop(g_sh.k);
}

static int SDLCALL call_from_kernel(void *arg)
{
    Shared *s = arg;
    /* A call made on the kernel thread would wait for itself: refused. */
    return sx_kernel_call(s->k, add_one, s, NULL);
}

static void test_kernel_refuses_call_from_itself(void)
{
    SDL_memset(&g_sh, 0, sizeof g_sh);
    g_sh.k = sx_kernel_start();
    int r = 0;
    CHECK(sx_kernel_call(g_sh.k, call_from_kernel, &g_sh, &r) == 0);
    CHECK(r == -1);
    CHECK(g_sh.counter == 0);
    CHECK(sx_kernel_call(g_sh.k, NULL, NULL, NULL) == -1);
    CHECK(sx_kernel_call(NULL, add_one, &g_sh, NULL) == -1);
    sx_kernel_stop(g_sh.k);
    sx_kernel_stop(NULL);
}

const TestCase kernel_tests[] = {
    {"kernel_many_callers_one_at_a_time", test_kernel_many_callers_one_at_a_time},
    {"kernel_refuses_call_from_itself", test_kernel_refuses_call_from_itself},
    {NULL, NULL},
};
