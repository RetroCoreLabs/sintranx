/*
 * native_programs.c - the native subsystem (see native_programs.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "native_programs.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#define ROWS_MAX 32

typedef struct
{
    const SxNativeProgram *program;
    void *host;
    SDL_AtomicInt running;
} Row;

typedef struct
{
    Row rows[ROWS_MAX];
    size_t count;
} Native;

/* What a program's SxProgram.instance is here. */
typedef struct
{
    Row *row;
    void *program; /* what the row's create gave */
} Instance;

static Row *find_row(Native *n, const char *name)
{
    for (size_t i = 0; i < n->count; i++)
    {
        if (strcmp(n->rows[i].program->name, name) == 0)
        {
            return &n->rows[i];
        }
    }
    return NULL;
}

/* A file of the native kind: a WebAssembly module run by libwasmvm (plan-native-apps.md, step 6),
 * not run yet. */
static bool is_native_file(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot != NULL && strcasecmp(dot, ".snx") == 0;
}

static SxClaim native_claims(void *state, const char *path)
{
    return (find_row(state, path) != NULL || is_native_file(path)) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static void *native_bring_up(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    Native *n = SDL_calloc(1, sizeof *n);
    if (n == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
    }
    return n;
}

static void native_take_down(void *state)
{
    SDL_free(state);
}

static int native_prepare(void *state, SxProgram *p, char *why, size_t whyn)
{
    Row *row = find_row(state, p->path);
    if (row == NULL)
    {
        (void)snprintf(why, whyn, "%s: native files: not in sintranx yet", p->path);
        return -1;
    }
    if (SDL_AddAtomicInt(&row->running, 1) >= (int)row->program->most)
    {
        (void)SDL_AddAtomicInt(&row->running, -1);
        (void)snprintf(why, whyn, "%s: %u already running", p->path, row->program->most);
        return -1;
    }
    Instance *i = SDL_calloc(1, sizeof *i);
    if (i != NULL)
    {
        i->row = row;
        i->program = row->program->create(p, row->host);
    }
    if (i == NULL || i->program == NULL)
    {
        SDL_free(i);
        (void)SDL_AddAtomicInt(&row->running, -1);
        (void)snprintf(why, whyn, "%s: not started (no SINTRAN core, or no memory)", p->path);
        return -1;
    }
    (void)snprintf(p->what, sizeof p->what, "%s", row->program->what);
    p->memory_size = row->program->memory_size;
    p->on_desktop = (row->program->run == NULL);
    p->instance = i;
    return 0;
}

static SxProgramEnd native_run(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    const Instance *i = p->instance;
    i->row->program->run(i->program, p);
    if (__atomic_load_n(&p->stop, __ATOMIC_ACQUIRE) != 0)
    {
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    }
    return SX_END_ENDED;
}

/* Its windows close, its wait ends and every later window call of it is refused (proc.h). */
static void native_stop(SxProgram *p)
{
    (void)sx_proc_stop(p->procs, p->number); /* it is there: it has not been ended */
}

static void native_release(SxProgram *p)
{
    Instance *i = p->instance;
    i->row->program->destroy(i->program);
    (void)SDL_AddAtomicInt(&i->row->running, -1);
    SDL_free(i);
}

static const SxSubsystem SUBSYSTEM = {.name = "native",
                                      .machine = SX_MACHINE_NATIVE,
                                      .places = 0,
                                      .claims = native_claims,
                                      .bring_up = native_bring_up,
                                      .take_down = native_take_down,
                                      .prepare = native_prepare,
                                      .run = native_run,
                                      .stop = native_stop,
                                      .release = native_release};

const SxSubsystem *sx_native_subsystem(void)
{
    return &SUBSYSTEM;
}

int sx_native_add(SxSubsystems *ss, const SxNativeProgram *program, void *host)
{
    Native *n = sx_subsystems_state(ss, &SUBSYSTEM);
    if (n == NULL || program == NULL || n->count >= ROWS_MAX ||
        find_row(n, program->name) != NULL)
    {
        return -1;
    }
    n->rows[n->count].program = program;
    n->rows[n->count].host = host;
    n->count++;
    return 0;
}

void *sx_native_instance(SxSubsystems *ss, uint32_t number)
{
    const SxSubsystem *sub = NULL;
    const SxProgram *p = sx_program_look(ss, number, &sub);
    return (p != NULL && sub == &SUBSYSTEM) ? ((const Instance *)p->instance)->program : NULL;
}

bool sx_native_is_system(SxSubsystems *ss, uint32_t number)
{
    const SxSubsystem *sub = NULL;
    const SxProgram *p = sx_program_look(ss, number, &sub);
    return p != NULL && sub == &SUBSYSTEM && ((const Instance *)p->instance)->row->program->system;
}
