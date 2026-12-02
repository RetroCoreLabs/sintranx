/*
 * notice.c - a box with a text and an OK button (see notice.h).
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
