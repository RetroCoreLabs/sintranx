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

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "mon_session.h"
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
static int mon500_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    int res = -1;
    if (sx_kernel_call((SxKernel *)mon_host, fn, arg, &res) != 0)
    {
        return -1;
    }
    return res;
}

/* The machines made here: one. nd-lang's plan-many-cpus says what more need. */
#define ND500_PLACES 1

/* One machine and what its program needs. */
typedef struct
{
    Nd500Machine machine;
    Nd500Cpu cpu;
    Mon500Job job;
    Nd500RunResult result;
} Place500;

typedef struct
{
    SxKernel *kernel;
    Place500 *places[ND500_PLACES];
} Nd500;

static SxClaim nd500_claims(void *state, const char *path)
{
    (void)state;
    const char *dot = strrchr(path, '.');
    return (dot != NULL && strcasecmp(dot, ".dom") == 0) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static int nd500_start_call(void *arg)
{
    Place500 *m = arg;
    nd500_run_machine_start(&m->machine, &m->cpu, NULL, 0);
    return 0;
}

static int nd500_stop_call(void *arg)
{
    Place500 *m = arg;
    nd500_run_machine_stop(&m->machine, &m->cpu);
    return 0;
}

static void nd500_take_down(void *state)
{
    Nd500 *n = state;
    for (size_t i = 0; i < ND500_PLACES; i++)
    {
        if (n->places[i] != NULL)
        {
            (void)sx_kernel_call(n->kernel, nd500_stop_call, n->places[i], NULL);
            SDL_free(n->places[i]);
        }
    }
    SDL_free(n);
}

/* The ND-500 machine of `nd500x --shell`, set up on the kernel thread: it gives ndmonlib its
 * services and file table. */
static void *nd500_bring_up(SxKernel *k, char *why, size_t whyn)
{
    Nd500 *n = SDL_calloc(1, sizeof *n);
    if (n == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    n->kernel = k;
    for (size_t i = 0; i < ND500_PLACES; i++)
    {
        Place500 *m = SDL_calloc(1, sizeof *m);
        int res = -1;
        if (m == NULL || sx_kernel_call(k, nd500_start_call, m, &res) != 0 || res != 0)
        {
            SDL_free(m);
            nd500_take_down(n);
            (void)snprintf(why, whyn, "the ND-500 machine did not start");
            return NULL;
        }
        n->places[i] = m;
    }
    return n;
}

/* How a placed program's run ended, and its text for the user. */
static SxProgramEnd tell_end(const Nd500RunResult *res, char *msg, size_t msgn)
{
    const char *dump = (res->dump.name[0] != '\0') ? res->dump.name : res->dump.why;
    const char *before = (res->dump.name[0] != '\0') ? "\n-- dump " : "\n-- no dump: ";
    switch (res->end)
    {
    case ND500_RUN_ENDED:
        return SX_END_ENDED;
    case ND500_RUN_ABORTED:
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND500_RUN_INPUT_ENDED:
        (void)snprintf(msg, msgn, "the program waits for input and none can come");
        return SX_END_MON_STOP;
    case ND500_RUN_MON_STOP:
    case ND500_RUN_FAULT:
    case ND500_RUN_FAULTS:
    case ND500_RUN_STEP_LIMIT:
        (void)snprintf(msg, msgn, "%s%s%s%s",
                       (res->end == ND500_RUN_STEP_LIMIT) ? "the limit of instructions is reached"
                       : (res->text[0] != '\0')           ? res->text
                                                          : "the CPU stopped",
                       (dump[0] != '\0') ? before : "", dump, (dump[0] != '\0') ? " --\n" : "");
        return (res->end == ND500_RUN_MON_STOP)     ? SX_END_MON_STOP
               : (res->end == ND500_RUN_STEP_LIMIT) ? SX_END_UNKNOWN
                                                    : SX_END_FAULT;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)res->end);
        return SX_END_UNKNOWN;
    }
}

static SxProgramEnd run_nd500(void *state, SxProgram *p, char *msg, size_t msgn)
{
    Place500 *m = ((Nd500 *)state)->places[p->place];
    Mon500Job *mj = &m->job;
    memset(mj, 0, sizeof *mj);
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
    req.mon_host = p->kernel;
    Nd500RunResult *res = &m->result;
    char why[512] = "";
    if (nd500_run_program(&req, p->path, res, why, sizeof why) == ND500_RUN_PLACE_FAILED)
    {
        (void)snprintf(msg, msgn, "%s: %s", p->path, why);
        return SX_END_NOT_LOADED;
    }
    return tell_end(res, msg, msgn);
}

static const SxSubsystem SUBSYSTEM = {.name = "ND-500",
                                      .engine = "nd500x",
                                      .machine = SX_MACHINE_ND500,
                                      .places = ND500_PLACES,
                                      .claims = nd500_claims,
                                      .bring_up = nd500_bring_up,
                                      .take_down = nd500_take_down,
                                      .run = run_nd500,
                                      .stop = sx_program_wake_window,
                                      .window_memory = sx_nd500_window_memory};

const SxSubsystem *sx_nd500_subsystem(void)
{
    return &SUBSYSTEM;
}
