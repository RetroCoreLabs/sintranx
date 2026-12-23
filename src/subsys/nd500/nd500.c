/*
 * nd500.c - the ND-500 subsystem (see nd500.h): nd500x through its run-one-program library.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The CPU runs on the program's thread; every MON call, and the run library's own ndmonlib
 * steps, run on the kernel thread while it waits.
 */
#include "nd500.h"
#include "nd500_domain.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "mon_session.h"
#include "mon_wait.h"
#include "nd500_run.h"
#include "nd500_window.h"
#include "program.h"

typedef struct
{
    SxKernel *kernel;
    Nd500MonGlue glue;
    const SxProgram *program;
    Nd500Cpu *cpu;
    const Nd500MonCall *call;
    uint32_t *out_resolved;
    int result;
} Mon500Job;

static int mon500_call(void *arg)
{
    Mon500Job *m = arg;
    m->result = nd500_mon_glue_call(&m->glue, m->cpu, m->call, m->out_resolved);
    return 0;
}

/* The CPU's MON handler, on the terminal thread: the call runs on the kernel thread while the
 * CPU waits here (the glue reads and writes the CPU's memory, which nothing else touches
 * meanwhile). */
static int mon500_handler(void *context, Nd500Cpu *cpu, const Nd500MonCall *call,
                          uint32_t *out_resolved)
{
    Mon500Job *m = context;
    m->cpu = cpu;
    m->call = call;
    m->out_resolved = out_resolved;
    if (m->program->room != NULL)
    {
        m->program->room(m->program->room_ctx, &m->program->stop);
    }
    if (sx_kernel_call(m->kernel, mon500_call, m, NULL) != 0)
    {
        (void)snprintf(m->glue.stop_text, sizeof m->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)call->mon_number);
        return 0;
    }
    return m->result;
}

/* nd500_run's own ndmonlib steps (begin, the ESCAPE poll, the input wait, release): on the
 * kernel thread. The input wait blocks it (BUGS.md S6). */
typedef struct
{
    const Mon500Job *mj;
    int (*fn)(void *arg);
    void *arg;
} Enter500;

/* On the kernel thread: a step of nd500_run for a session that has ended is not made. The first
 * step (nd500_run.c run_mon_begin) opens the scratch file (mon_ensure_scratch_file); after
 * mon_session_end has given the session's files back it would stay open for ever (the same case
 * as nd100.c load_call). The check is in the same kernel call as the step, so the session's end
 * cannot come between them. The program's first monitor call is then stopped by name by
 * ndmonlib's dispatch (mon_session.h: a call made for an ended session). */
static int enter500_call(void *arg)
{
    const Enter500 *e = arg;
    const MonSession *m = e->mj->program->mon;
    if (m != NULL && m->ended)
    {
        return -1;
    }
    return e->fn(e->arg);
}

static int mon500_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    const Mon500Job *mj = mon_host;
    Enter500 e = {.mj = mj, .fn = fn, .arg = arg};
    int res = -1;
    if (sx_kernel_call(mj->kernel, enter500_call, &e, &res) != 0)
    {
        return -1;
    }
    return res;
}

/* The machine of one run and what its program needs. */
typedef struct
{
    Nd500Machine machine;
    Nd500Cpu cpu;
    Mon500Job job;
    Nd500RunResult result;
} Run500;

static SxClaim nd500_claims(void *state, const char *path)
{
    (void)state;
    const char *dot = strrchr(path, '.');
    return (dot != NULL && strcasecmp(dot, ".dom") == 0) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

/* The SINTRAN tables are set up once, by sx_core_start; a machine's start leaves them alone. */
static void *nd500_bring_up(SxKernel *k, char *why, size_t whyn)
{
    static int up; /* each run makes its own machine: there is no state */
    sx_nd500_domain_set_kernel(
        k); /* 60B's domains make their monitor calls on it (nd500_domain.h) */
    (void)why;
    (void)whyn;
    return &up;
}

static void nd500_take_down(void *state)
{
    (void)state;
    sx_nd500_domain_set_kernel(NULL);
}

/* On the kernel thread: a start writes nd500x's table of monitor-call services, the one thing all
 * machines share. -1: no memory. */
static int nd500_start_call(void *arg)
{
    Run500 *m = arg;
    nd500_run_machine_start(&m->machine, &m->cpu, NULL, 0);
    return (m->machine.memory != NULL && m->machine.share != NULL && m->cpu.mmu != NULL) ? 0 : -1;
}

/* The machine and CPU of `nd500x --shell` for one run. NULL: not made; msg says why. */
static Run500 *new_machine(SxKernel *k, char *msg, size_t msgn)
{
    Run500 *m = SDL_calloc(1, sizeof *m);
    int res = -1;
    if (m == NULL)
    {
        (void)snprintf(msg, msgn, "no memory for an ND-500 machine");
        return NULL;
    }
    if (sx_kernel_call(k, nd500_start_call, m, &res) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        SDL_free(m);
        return NULL;
    }
    if (res != 0)
    {
        nd500_run_machine_stop(&m->machine, &m->cpu);
        (void)snprintf(msg, msgn, "no memory for an ND-500 machine");
        SDL_free(m);
        return NULL;
    }
    return m;
}

/* How a placed program's run ended, and its text for the user. */
static SxProgramEnd tell_end(const Nd500RunResult *res, char *msg, size_t msgn)
{
    /* The dump (ndmonlib docs/dump-files.md) is named in the host log only: SINTRAN III shows the
     * user no dump (owner 2026-12-11, PLAN B8). */
    if (res->dump.name[0] != '\0')
    {
        SDL_Log("sintranx: the ended ND-500 program's dump is %s", res->dump.name);
    }
    else if (res->dump.why[0] != '\0')
    {
        SDL_Log("sintranx: no dump of the ended ND-500 program: %s", res->dump.why);
    }
    switch (res->end)
    {
    case ND500_RUN_ENDED:
        return SX_END_ENDED;
    case ND500_RUN_ABORTED:
        if (res->abort == ND500_RUN_ABORT_ESCAPE)
        {
            /* ESCAPE while the program ran outside a monitor call. Lane 2 (PLAN H20 (2), PLANC-500
             * probe LOOPY, `ND LOOPY`, ESCAPE): CR LF, " *** N500 USER BREAK AT:  1        27B ***",
             * CR LF, @. The address is right-aligned in 10 characters (also so in nd-lang
             * domain-load-object-entry-2026-12-09.md and log-in-out-2026-12-02.md); the segment
             * was only ever seen as 1, after two spaces. P is where the loop was caught. */
            (void)snprintf(msg, msgn, "\r\n *** N500 USER BREAK AT:  %o%10oB ***\r\n",
                           (unsigned)res->p_segment, (unsigned)res->p_address);
            return SX_END_USER_BREAK;
        }
        if (res->abort == ND500_RUN_ABORT_ESCAPE_CALL)
        {
            /* ESCAPE while the program waits in a monitor call that ends as a user break (1B,
             * 310B, 503B, 104B). Lane 2 (PLAN H20 round 7, IN01.DOM, `ND IN01`, ESCAPE at its
             * read): CR LF, " *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  1      4346B ***",
             * CR LF, @. 4346B is where the call returns to, which nd500x 7f154c4 gives as p. */
            (void)snprintf(msg, msgn,
                           "\r\n *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  %o%10oB ***\r\n",
                           (unsigned)res->p_segment, (unsigned)res->p_address);
            return SX_END_USER_BREAK;
        }
        /* The host's own stops (stop flag, debugger, a call wait ended otherwise): not a SINTRAN
         * text. */
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND500_RUN_INPUT_ENDED:
        (void)snprintf(msg, msgn, "the program waits for input and none can come");
        return SX_END_MON_STOP;
    case ND500_RUN_MON_STOP:
    case ND500_RUN_FAULT:
    case ND500_RUN_FAULTS:
    case ND500_RUN_STEP_LIMIT:
        (void)snprintf(msg, msgn, "%s",
                       (res->end == ND500_RUN_STEP_LIMIT) ? "the limit of instructions is reached"
                       : (res->text[0] != '\0')           ? res->text
                                                          : "the CPU stopped");
        return (res->end == ND500_RUN_MON_STOP)     ? SX_END_MON_STOP
               : (res->end == ND500_RUN_STEP_LIMIT) ? SX_END_UNKNOWN
                                                    : SX_END_FAULT;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)res->end);
        return SX_END_UNKNOWN;
    }
}

/* The machine's stop makes no ndmonlib call, so it is not made on the kernel thread. */
static SxProgramEnd run_nd500(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    Run500 *m = new_machine(p->kernel, msg, msgn);
    if (m == NULL)
    {
        return SX_END_NOT_LOADED;
    }
    Mon500Job *mj = &m->job;
    mj->kernel = p->kernel;
    mj->program = p;
    mj->glue.session = p->mon;
    mj->glue.collect_stop = 1;
    Nd500RunRequest req;
    memset(&req, 0, sizeof req);
    req.machine = &m->machine;
    req.cpu = &m->cpu;
    req.args = p->args;
    req.session = p->mon;
    req.console = p->mon->console; /* the session's own, set once when it was made */
    req.stop_flag = &p->stop;
    req.mon_handler = mon500_handler;
    req.mon_context = mj;
    req.mon_glue = &mj->glue;
    req.mon_enter = mon500_enter;
    req.mon_host = mj; /* mon500_enter: the kernel and the program's session */
    char why[512] = "";
    SxProgramEnd end = SX_END_NOT_LOADED;
    if (nd500_run_program(&req, p->path, &m->result, why, sizeof why) == ND500_RUN_PLACE_FAILED)
    {
        /* nd500x's text as it is: it names the file itself, and for a free segment it is SINTRAN's
         * own two lines, which lane 2 prints with nothing in front (BUGS S76) */
        (void)snprintf(msg, msgn, "%s", why);
    }
    else
    {
        end = tell_end(&m->result, msg, msgn);
    }
    nd500_run_machine_stop(&m->machine, &m->cpu);
    SDL_free(m);
    return end;
}

/* SxSubsystem.stop: the window call's wait, and ndmonlib's waits for time (104B, 267B: mon_wait_time
 * ends early only when woken; mon_wait.h, sintranx PLAN D8). sx_program_stop has set the stop flag. */
static void stop_run(SxProgram *p)
{
    sx_program_wake_window(p);
    mon_wait_wake();
}

static const SxSubsystem SUBSYSTEM = {.name = "ND-500",
                                      .engine = "nd500x",
                                      .machine = SX_MACHINE_ND500,
                                      .places = SX_ND500_MACHINES,
                                      .claims = nd500_claims,
                                      .bring_up = nd500_bring_up,
                                      .take_down = nd500_take_down,
                                      .run = run_nd500,
                                      .stop = stop_run,
                                      .window_memory = sx_nd500_window_memory};

const SxSubsystem *sx_nd500_subsystem(void)
{
    return &SUBSYSTEM;
}
