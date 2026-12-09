/*
 * batch.c - the batch processes' hidden sessions (batch.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * On SINTRAN III a batch process is an RT program with a command processor of its own and no
 * terminal (BATCH starts it, ITEM5-BATCH.md in NDInsight's S3CP carve); WHO-IS-ON shows it as
 * terminal 670 for process 1 (lane 2). Here each process that gets a job has a thread with a
 * console that no window shows and a session of its own, given to ndmonlib as the process
 * (mon_batch_bind). The thread waits until ndmonlib says the process has a job (mon_batch_set_ready,
 * called inside APPEND-BATCH), then runs every job of the queue: mon_batch_job_begin (the @ENTER
 * log-in and the heading), the job's lines through the shell's command line and program start
 * (sx_shell_job_lines), mon_batch_job_end (the end of the job). A job or a form that is not built
 * is named in the log (sintranx BUGS S41) and the next job is taken.
 */
#include "batch.h"

#include "console.h"
#include "ndmon/mon_batch.h"
#include "ndmon/mon_mode.h"
#include "ndmon/mon_session.h"
#include "shell.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
    SDL_Thread *thread;
    bool pending; /* ndmonlib said a job waits */
    bool busy;    /* the thread is running jobs */
} BatchThread;

static struct
{
    SxRunner *runner;
    SDL_Mutex *lock;
    SDL_Condition *cond;
    bool quit;
    BatchThread proc[MON_BATCH_MAX];
} g;

typedef struct
{
    unsigned n;
    char why[400];
} JobCall;

/* On the kernel thread, the batch session served. */
static int begin_call(void *arg)
{
    JobCall *j = arg;
    (void)mon_batch_bind(j->n, mon_session()); /* again after ABORT-BATCH and BATCH */
    return mon_batch_job_begin(j->n, j->why, sizeof j->why);
}

static int end_call(void *arg)
{
    JobCall *j = arg;
    return mon_batch_job_end(j->n, j->why, sizeof j->why);
}

static int unbind_call(void *arg)
{
    const JobCall *j = arg;
    mon_batch_unbind(j->n);
    return 0;
}

static int thread_main(void *arg)
{
    const unsigned n = (unsigned)(uintptr_t)arg;
    BatchThread *t = &g.proc[n - 1u];
    SxConsole *con = sx_console_create();
    SxSession *s = (con != NULL) ? sx_session_create_plain(g.runner, con, "SYSTEM", 0) : NULL;
    if (s == NULL)
    {
        SDL_Log("batch process %u: no session for it; its jobs are not run (sintranx BUGS S41)", n);
    }
    for (;;)
    {
        SDL_LockMutex(g.lock);
        while (!t->pending && !g.quit)
        {
            SDL_WaitCondition(g.cond, g.lock);
        }
        if (g.quit)
        {
            t->busy = false;
            SDL_BroadcastCondition(g.cond);
            SDL_UnlockMutex(g.lock);
            break;
        }
        t->pending = false;
        t->busy = true;
        SDL_UnlockMutex(g.lock);
        while (s != NULL && !g.quit)
        {
            JobCall j = {n, ""};
            int rc = 0;
            if (sx_session_kernel_call(g.runner, s, begin_call, &j, &rc) != 0 || rc == 0)
            {
                break;
            }
            if (rc < 0)
            {
                SDL_Log("batch process %u: a job not run: %s (sintranx BUGS S41)", n, j.why);
                continue;
            }
            char why[400];
            if (sx_shell_job_lines(con, g.runner, s, why, sizeof why) == MON_MODE_STOP)
            {
                SDL_Log("batch process %u: the job stopped at a form not built: %s (sintranx BUGS S41)",
                        n, why);
            }
            j.why[0] = '\0';
            if (sx_session_kernel_call(g.runner, s, end_call, &j, &rc) == 0 && rc != 0)
            {
                SDL_Log("batch process %u: the end of the job: %s (sintranx BUGS S41)", n, j.why);
            }
        }
        SDL_LockMutex(g.lock);
        t->busy = false;
        SDL_BroadcastCondition(g.cond);
        SDL_UnlockMutex(g.lock);
    }
    if (s != NULL)
    {
        JobCall j = {n, ""};
        (void)sx_session_kernel_call(g.runner, s, unbind_call, &j, NULL);
        sx_console_close(con);
        sx_session_destroy(g.runner, s);
    }
    if (con != NULL)
    {
        sx_console_destroy(con);
    }
    return 0;
}

/* On the kernel thread, inside APPEND-BATCH: wake (or make) the process's thread. */
static void ready(unsigned n, void *ctx)
{
    (void)ctx;
    if (n < 1u || n > MON_BATCH_MAX || g.lock == NULL)
    {
        return;
    }
    BatchThread *t = &g.proc[n - 1u];
    SDL_LockMutex(g.lock);
    t->pending = true;
    if (t->thread == NULL && !g.quit)
    {
        char name[32];
        (void)snprintf(name, sizeof name, "batch %u", n);
        t->thread = SDL_CreateThread(thread_main, name, (void *)(uintptr_t)n);
        if (t->thread == NULL)
        {
            t->pending = false;
            SDL_Log("batch process %u: no thread: %s; its jobs are not run (sintranx BUGS S41)", n,
                    SDL_GetError());
        }
    }
    SDL_BroadcastCondition(g.cond);
    SDL_UnlockMutex(g.lock);
}

static int set_ready_call(void *arg)
{
    (void)arg;
    mon_batch_set_ready(ready, NULL);
    return 0;
}

int sx_batch_start(SxRunner *r)
{
    if (r == NULL || g.lock != NULL)
    {
        return -1;
    }
    g.runner = r;
    g.quit = false;
    g.lock = SDL_CreateMutex();
    g.cond = SDL_CreateCondition();
    if (g.lock == NULL || g.cond == NULL)
    {
        sx_batch_stop();
        return -1;
    }
    if (sx_kernel_call(sx_runner_kernel(r), set_ready_call, NULL, NULL) != 0)
    {
        sx_batch_stop();
        return -1;
    }
    return 0;
}

static int clear_ready_call(void *arg)
{
    (void)arg;
    mon_batch_set_ready(NULL, NULL);
    return 0;
}

void sx_batch_stop(void)
{
    if (g.runner != NULL && g.lock != NULL)
    {
        (void)sx_kernel_call(sx_runner_kernel(g.runner), clear_ready_call, NULL, NULL);
    }
    if (g.lock != NULL)
    {
        SDL_LockMutex(g.lock);
        g.quit = true;
        SDL_BroadcastCondition(g.cond);
        SDL_UnlockMutex(g.lock);
        for (unsigned i = 0; i < MON_BATCH_MAX; i++)
        {
            if (g.proc[i].thread != NULL)
            {
                SDL_WaitThread(g.proc[i].thread, NULL);
            }
        }
    }
    if (g.cond != NULL)
    {
        SDL_DestroyCondition(g.cond);
    }
    if (g.lock != NULL)
    {
        SDL_DestroyMutex(g.lock);
    }
    memset(&g, 0, sizeof g);
}

int sx_batch_wait_idle(unsigned timeout_ms)
{
    if (g.lock == NULL)
    {
        return 0;
    }
    const Uint64 end = SDL_GetTicks() + timeout_ms;
    SDL_LockMutex(g.lock);
    for (;;)
    {
        bool idle = true;
        for (unsigned i = 0; i < MON_BATCH_MAX; i++)
        {
            idle = idle && !g.proc[i].pending && !g.proc[i].busy;
        }
        const Uint64 now = SDL_GetTicks();
        if (idle || now >= end)
        {
            SDL_UnlockMutex(g.lock);
            return idle ? 0 : -1;
        }
        (void)SDL_WaitConditionTimeout(g.cond, g.lock, (Sint32)(end - now));
    }
}
