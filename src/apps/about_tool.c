/*
 * about_tool.c - "About sintranx" (about_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "about_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_session.h"
#include "sysinfo.h"
#include "wincalls.h"

/* On the kernel thread: ndmonlib's part of the About text. */
static int live_call(void *arg)
{
    SxSysinfoLive *live = arg;
    const MonSystem *sys = mon_system();
    live->xmsg_number = sys->xmsg_system_number;
    (void)snprintf(live->xmsg_name, sizeof live->xmsg_name, "%s", sys->xmsg_system_name);
    live->terminals = sys->terminal_count;
    for (const MonSession *m = sys->sessions; m != NULL; m = m->next)
    {
        live->logged_in += m->logged_in ? 1u : 0u;
    }
    return 0;
}

int sx_about_live(SxRunner *r, SxSysinfoLive *live)
{
    if (r == NULL || live == NULL || sx_kernel_call(sx_runner_kernel(r), live_call, live, NULL) != 0)
    {
        return -1;
    }
    const char *root = sx_runner_root(r);
    (void)snprintf(live->root, sizeof live->root, "%s", (root != NULL) ? root : "");
    return 0;
}

// clang-format off
enum
{
    AREA_CHARS = 96, /* a submodule's commit line */
    AREA_ROWS = 26
};
// clang-format on

typedef struct
{
    SxCalls c;
    uint32_t window;
    uint32_t bar;        /* the menu bar: File */
    uint32_t close_item; /* File, Close: as the close box */
    uint32_t area;       /* the text, read only */
    uint32_t copy;       /* Copy: the whole text to the clipboard */
    uint32_t refresh;    /* Refresh: read it again */
    uint32_t note;
    char text[SX_SYSINFO_TEXT_MAX];
    size_t length;
} Tool;

/* Read the text again and put it in the area. */
static void refresh(Tool *t)
{
    t->length = sx_sysinfo_text(t->text, sizeof t->text);
    (void)sx_calls_put_area(&t->c, t->area, (const uint8_t *)t->text, t->length);
}

/* The whole text selected, then the area's own Copy (window-call-design.md 18): the clipboard
 * gets it as the host's text. */
static void copy(Tool *t)
{
    (void)sx_calls_set(&t->c, t->area, SX_WIN_PROP_SELECT_START, 0);
    (void)sx_calls_set(&t->c, t->area, SX_WIN_PROP_SELECT_END, (uint32_t)t->length);
    const int rc = sx_calls_edit(&t->c, t->area, SX_WIN_EDIT_COPY);
    (void)sx_calls_set(&t->c, t->area, SX_WIN_PROP_SELECT_START, 0);
    (void)sx_calls_set(&t->c, t->area, SX_WIN_PROP_SELECT_END, 0);
    sx_calls_set_text(&t->c, t->note,
                      rc == 0 ? "Copied to the clipboard." : "The copy was refused.");
}

static bool make_window(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int area_w = sx_calls_list_w(AREA_CHARS);
    const int win_w = area_w + (2 * m);
    const int area_y = rh + m; /* below the menu bar, one row (wincall.c) */
    const int area_h = (AREA_ROWS * rh) + 2;
    const int buttons_y = area_y + area_h + gap;
    const int note_y = buttons_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + rh + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "About sintranx");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    t->area = sx_calls_create(&t->c, SX_WIN_TEXT_AREA, t->window,
                              (SxRect){m, area_y, area_w, area_h}, "");
    t->copy = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){m, buttons_y, 0, 0},
                              "Copy");
    t->refresh = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                 (SxRect){m + sx_calls_button_w("Copy") + gap, buttons_y, 0, 0},
                                 "Refresh");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), rh},
                              "Copy puts all of it on the clipboard as text.");
    if (t->bar == 0 || file == 0 || t->close_item == 0 || t->area == 0 || t->copy == 0 ||
        t->refresh == 0 || t->note == 0)
    {
        return false;
    }
    (void)sx_calls_set(&t->c, t->area, SX_WIN_PROP_READ_ONLY, 1);
    return true;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t);
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        if (ev.window != t->window)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_CLICK && ev.element == t->copy)
        {
            copy(t);
        }
        else if (ev.kind == SX_WIN_EV_CLICK && ev.element == t->refresh)
        {
            refresh(t);
            sx_calls_set_text(&t->c, t->note, "Read again.");
        }
    }
    sx_calls_close(&t->c, t->window);
}

static void tool_destroy(void *program)
{
    SDL_free(program);
}

static void *tool_create(SxProgram *p, void *host)
{
    (void)p;
    (void)host;
    return SDL_calloc(1, sizeof(Tool));
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "About sintranx";
    tool_loop(t);
}

const SxNativeProgram *sx_about_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "About sintranx",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
