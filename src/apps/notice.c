/*
 * notice.c - boxes with a text and buttons (see notice.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "notice.h"

#include <SDL3/SDL.h>

#include "editdialogs.h"
#include "wincalls.h"

static void *notice_create(SxProgram *p, void *host)
{
    (void)p;
    (void)host;
    return SDL_calloc(1, sizeof(SxCalls));
}

static void notice_run(void *program, SxProgram *p)
{
    static const char *const BUTTONS[3] = {"OK", NULL, NULL};
    SxCalls *c = program;
    c->w = sx_procs_win(p->procs);
    c->number = p->number;
    c->mem = sx_proc_memory(p->procs, p->number, &c->memory);
    c->who = "SINTRAN";
    c->box_flags = SX_WIN_FLAG_SYSTEM;
    (void)sx_dlg_ask(c, "Notice", p->args, BUTTONS); /* every answer closes it */
}

const SxNativeProgram *sx_notice_program(void)
{
    static const SxNativeProgram ROW = {.name = "Notice",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = notice_create,
                                        .run = notice_run,
                                        .destroy = SDL_free};
    return &ROW;
}

/* ---- the log-out and shutdown questions ---- */

typedef struct
{
    SxCalls calls;
    SDL_AtomicInt *answer;
} Question;

static void *question_create(SxProgram *p, void *host)
{
    (void)p;
    Question *q = SDL_calloc(1, sizeof *q);
    if (q != NULL)
    {
        q->answer = host;
    }
    return q;
}

static void question_ask(Question *q, SxProgram *p, const char *title, const char *yes)
{
    const char *const buttons[3] = {yes, "Cancel", NULL};
    SxCalls *c = &q->calls;
    c->w = sx_procs_win(p->procs);
    c->number = p->number;
    c->mem = sx_proc_memory(p->procs, p->number, &c->memory);
    c->who = "SINTRAN";
    c->box_flags = SX_WIN_FLAG_SYSTEM;
    const int answer = sx_dlg_ask(c, title, p->args, buttons);
    if (answer != SX_DLG_STOPPED)
    {
        SDL_SetAtomicInt(q->answer, (answer == 0) ? SX_QUESTION_YES : SX_QUESTION_CANCEL);
    }
}

static void logout_run(void *program, SxProgram *p)
{
    question_ask(program, p, "Log out", "Log out anyway");
}

static void shutdown_run(void *program, SxProgram *p)
{
    question_ask(program, p, "Shut down", "Shut down");
}

static void service_run(void *program, SxProgram *p)
{
    question_ask(program, p, "Stop a service", "Stop");
}

const SxNativeProgram *sx_logout_question_program(void)
{
    static const SxNativeProgram ROW = {.name = "Log-out question",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = question_create,
                                        .run = logout_run,
                                        .destroy = SDL_free};
    return &ROW;
}

const SxNativeProgram *sx_shutdown_question_program(void)
{
    static const SxNativeProgram ROW = {.name = "Shutdown question",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = question_create,
                                        .run = shutdown_run,
                                        .destroy = SDL_free};
    return &ROW;
}

const SxNativeProgram *sx_service_question_program(void)
{
    static const SxNativeProgram ROW = {.name = "Service question",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = question_create,
                                        .run = service_run,
                                        .destroy = SDL_free};
    return &ROW;
}
