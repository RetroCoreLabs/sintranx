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
    (void)sx_dlg_ask(c, "sintranx", p->args, BUTTONS); /* every answer closes it */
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

/* ---- the log-out question ---- */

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

static void question_run(void *program, SxProgram *p)
{
    static const char *const BUTTONS[3] = {"Log out anyway", "Cancel", NULL};
    Question *q = program;
    SxCalls *c = &q->calls;
    c->w = sx_procs_win(p->procs);
    c->number = p->number;
    c->mem = sx_proc_memory(p->procs, p->number, &c->memory);
    const int answer = sx_dlg_ask(c, "Log out", p->args, BUTTONS);
    if (answer != SX_DLG_STOPPED)
    {
        SDL_SetAtomicInt(q->answer, (answer == 0) ? SX_QUESTION_YES : SX_QUESTION_CANCEL);
    }
}

const SxNativeProgram *sx_logout_question_program(void)
{
    static const SxNativeProgram ROW = {.name = "Log-out question",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = question_create,
                                        .run = question_run,
                                        .destroy = SDL_free};
    return &ROW;
}
