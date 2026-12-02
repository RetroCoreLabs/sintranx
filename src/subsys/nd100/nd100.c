/*
 * nd100.c - the ND-100 subsystem (see nd100.h): nd100x through its run-one-program library.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * What runs where:
 *   - the program's thread: the ND-100 CPU (nd100_run_execute), which stops at each MON;
 *   - the kernel thread: the program's load (nd100_run_load notes the program in the session
 *     being served), the command text for MON 12B, and every MON call (nd100_mon_glue_call).
 *     The session is made the one being served (mon_session_serve), and the program's CPU the one
 *     the thread works with (cpu_bind), around the load; the glue does both around each call.
 *
 * Each run has a CPU of its own (cpu_new), with its own memory, as nd100x is built here with
 * ND100X_CPU_LOCAL. It has no devices: IOX is a privileged instruction and ends the program. No
 * clock pulse reaches it, nor did one before: programs run on level 0 with the interrupt system off.
 */
#include "nd100.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "mon_file_table.h"
#include "mon_session.h"
#include "nd100_run.h"
#include "nd100_window.h"
#include "program.h"

typedef struct
{
    Nd100Cpu *cpu;
    struct MonSession *mon;
    const char *path;
    const char *args;
    Nd100Loaded loaded;
    Nd100LoadResult result;
    char why[512];
} LoadJob;

static int load_call(void *arg)
{
    LoadJob *j = arg;
    MonSession *before = mon_session_serve(j->mon);
    Nd100Cpu *cpu_before = cpu_bind(j->cpu);
    nd100x_ndmon_set_command_text(j->args);
    j->result = nd100_run_load(j->path, false, &j->loaded, j->why, sizeof j->why);
    (void)cpu_bind(cpu_before);
    (void)mon_session_serve(before);
    return 0;
}

typedef struct
{
    SxKernel *kernel;
    Nd100MonGlue glue;
    SxProgram *program;
    uint16_t mon;
    unsigned slices; /* of 5000 instructions, since ESCAPE was looked for */
} MonJob;

static int mon_call(void *arg)
{
    MonJob *m = arg;
    nd100_mon_glue_call(&m->glue, m->mon);
    return 0;
}

/* The CPU's MON handler, on the terminal thread: queue the call and wait for it. */
static void mon_handler(void *context, uint16_t mon_number)
{
    MonJob *m = context;
    m->mon = mon_number;
    if (m->program->room != NULL)
    {
        m->program->room(m->program->room_ctx, &m->program->stop);
    }
    if (sx_kernel_call(m->kernel, mon_call, m, NULL) != 0)
    {
        (void)snprintf(m->glue.stop_text, sizeof m->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)mon_number);
    }
}

/* nd100_run's own ndmonlib steps (the dump's): on the kernel thread. */
static int mon_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    int res = -1;
    return (sx_kernel_call((SxKernel *)mon_host, fn, arg, &res) == 0) ? res : -1;
}

static int poll_break_call(void *arg)
{
    const MonJob *m = arg;
    MonSession *before = mon_session_serve(m->program->mon);
    const int brk = mon_console_poll_user_break();
    (void)mon_session_serve(before);
    return brk;
}

/* Between slices, on the terminal thread: a program that asks for no input is ended by ESCAPE
 * too. As often as nd500x's run library looks (16384 instructions), or a little less. */
#define BREAK_SLICES 4u
static void poll_break(void *host)
{
    MonJob *m = host;
    if (++m->slices < BREAK_SLICES)
    {
        return;
    }
    m->slices = 0;
    int brk = 0;
    if (sx_kernel_call(m->kernel, poll_break_call, m, &brk) == 0 && brk != 0)
    {
        __atomic_store_n(&m->program->stop, 1, __ATOMIC_RELEASE);
    }
}

/* One run. */
typedef struct
{
    Nd100Cpu *cpu;
    LoadJob load;
    MonJob job;
    Nd100RunResult result;
} Run100;

static SxClaim nd100_claims(void *state, const char *path)
{
    (void)state;
    const char *dot = strrchr(path, '.');
    if (dot != NULL && (strcasecmp(dot, ".prog") == 0 || strcasecmp(dot, ".bpun") == 0))
    {
        return SX_CLAIM_TYPE;
    }
    return SX_CLAIM_OTHER; /* a file named with a type of its own, e.g. QED:SYMB */
}

/* The settings and the instruction table of every CPU, once, before the first is made. */
static void *nd100_bring_up(SxKernel *k, char *why, size_t whyn)
{
    static int up; /* each run makes its own CPU: there is no state */
    (void)k;
    Nd100MachineSettings ms;
    nd100_run_machine_defaults(&ms); /* the machine of `nd100x --shell` */
    return (nd100_run_machine_start(&ms, why, whyn) == 0) ? &up : NULL;
}

static void nd100_take_down(void *state)
{
    (void)state;
    nd100_run_machine_stop();
}

/* How a run ended, and its text for the user. */
static SxProgramEnd tell_end(const Nd100RunResult *res, char *msg, size_t msgn)
{
    const char *dump = (res->dump.name[0] != '\0') ? res->dump.name : res->dump.why;
    const char *before = (res->dump.name[0] != '\0') ? "\n-- dump " : "\n-- no dump: ";
    switch (res->end)
    {
    case ND100_RUN_ENDED:
        return SX_END_ENDED;
    case ND100_RUN_ABORTED:
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND100_RUN_INPUT_ENDED:
        (void)snprintf(msg, msgn, "the program waits for input and none can come");
        return SX_END_MON_STOP;
    case ND100_RUN_WATCHPOINT:
        (void)snprintf(msg, msgn, "%s", res->text);
        return SX_END_UNKNOWN;
    case ND100_RUN_MON_STOP:
    case ND100_RUN_FAULT:
        (void)snprintf(msg, msgn, "%s%s%s%s", res->text, (dump[0] != '\0') ? before : "", dump,
                       (dump[0] != '\0') ? " --\n" : "");
        return (res->end == ND100_RUN_FAULT) ? SX_END_FAULT : SX_END_MON_STOP;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)res->end);
        return SX_END_UNKNOWN;
    }
}

/* Load the program into the run's CPU. False: not loaded; msg says why. */
static bool load_program(Run100 *m, const SxProgram *p, char *msg, size_t msgn)
{
    LoadJob *job = &m->load;
    job->cpu = m->cpu;
    job->mon = p->mon;
    job->path = p->path;
    job->args = p->args;
    if (sx_kernel_call(p->kernel, load_call, job, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return false;
    }
    if (job->result == ND100_LOAD_FAILED)
    {
        (void)snprintf(msg, msgn, "%s", job->why);
        return false;
    }
    if (job->result == ND100_LOAD_HELD)
    {
        (void)snprintf(msg, msgn, "%s: a :BPUN that does not start by itself (action %o)",
                       p->path, (unsigned)job->loaded.action);
        return false;
    }
    return true;
}

static SxProgramEnd execute(Run100 *m, SxProgram *p, char *msg, size_t msgn)
{
    MonJob *mj = &m->job;
    mj->kernel = p->kernel;
    mj->program = p;
    mj->glue.session = p->mon;
    mj->glue.collect_stop = 1;
    Nd100RunRequest req;
    memset(&req, 0, sizeof req);
    req.cpu = m->cpu;
    req.session = p->mon;
    req.stop_flag = &p->stop;
    req.tick = poll_break;
    req.host = mj;
    req.mon_handler = mon_handler;
    req.mon_context = mj;
    req.mon_glue = &mj->glue; /* how the run ended is read from the glue our handler uses */
    req.mon_enter = mon_enter; /* the dump's steps */
    req.mon_host = p->kernel;
    (void)nd100_run_execute(&req, &m->result);
    return tell_end(&m->result, msg, msgn);
}

static SxProgramEnd run_nd100(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    Run100 *m = SDL_calloc(1, sizeof *m);
    if (m == NULL)
    {
        (void)snprintf(msg, msgn, "no memory for an ND-100 CPU");
        return SX_END_NOT_LOADED;
    }
    m->cpu = cpu_new(msg, msgn);
    SxProgramEnd end = SX_END_NOT_LOADED;
    if (m->cpu != NULL && load_program(m, p, msg, msgn))
    {
        end = execute(m, p, msg, msgn);
    }
    cpu_free(m->cpu);
    SDL_free(m);
    return end;
}

static const SxSubsystem SUBSYSTEM = {.name = "ND-100",
                                      .engine = "nd100x",
                                      .machine = SX_MACHINE_ND100,
                                      .places = SX_ND100_MACHINES,
                                      .claims = nd100_claims,
                                      .bring_up = nd100_bring_up,
                                      .take_down = nd100_take_down,
                                      .run = run_nd100,
                                      .stop = sx_program_wake_window,
                                      .window_memory = sx_nd100_window_memory};

const SxSubsystem *sx_nd100_subsystem(void)
{
    return &SUBSYSTEM;
}
