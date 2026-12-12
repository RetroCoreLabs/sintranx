/*
 * time_tool.c - "Time & date", the read-only window on SINTRAN's clock (time_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "time_tool.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_clock.h"
#include "wincalls.h"

typedef struct
{
    char (*rows)[SX_TIME_ROW_MAX];
    size_t max;
    size_t n;
} RowsJob;

static void add(RowsJob *j, const char *text)
{
    if (j->n < j->max)
    {
        (void)snprintf(j->rows[j->n++], SX_TIME_ROW_MAX, "%s", text);
    }
}

/* On the kernel thread: ndmonlib's clock. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    char line[SX_TIME_ROW_MAX];
    const time_t now = mon_clock_now();
    struct tm s;
    if (mon_date_host_to_sintran(now, &s) != NULL)
    {
        (void)snprintf(line, sizeof line, "SINTRAN date: %04d-%02d-%02d  time %02d.%02d.%02d",
                       s.tm_year + 1900, s.tm_mon + 1, s.tm_mday, s.tm_hour, s.tm_min, s.tm_sec);
    }
    else
    {
        (void)snprintf(line, sizeof line, "SINTRAN date: the host cannot break its time down");
    }
    add(j, line);
    struct tm h;
    if (localtime_r(&now, &h) != NULL)
    {
        char zone[16];
        (void)strftime(zone, sizeof zone, "%Z", &h);
        (void)snprintf(line, sizeof line, "Host date:    %04d-%02d-%02d  time %02d.%02d.%02d  zone %s",
                       h.tm_year + 1900, h.tm_mon + 1, h.tm_mday, h.tm_hour, h.tm_min, h.tm_sec,
                       zone);
        add(j, line);
    }
    (void)snprintf(line, sizeof line, "Date rule:    the host's date %d years back, fixed",
                   MON_DATE_YEARS_BACK);
    add(j, line);
    add(j, mon_clock_is_deterministic() ? "Clock:        pinned to a fixed instant"
                                        : "Clock:        the host's clock");
    const uint32_t units = mon_clock_system_basic_units(); /* 1/50 s */
    const uint32_t secs = units / 50u;
    (void)snprintf(line, sizeof line, "Up for:       %u h %02u min %02u s", secs / 3600u,
                   (secs / 60u) % 60u, secs % 60u);
    add(j, line);
    return 0;
}

size_t sx_time_rows(SxRunner *r, char rows[][SX_TIME_ROW_MAX], size_t max)
{
    RowsJob j = {rows, max, 0};
    if (r == NULL || rows == NULL ||
        sx_kernel_call(sx_runner_kernel(r), rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    return j.n;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 60,
    LIST_ROWS = 6,
    ROWS_MAX = 16,
    REFRESH_MS = 1000
};
// clang-format on

typedef struct
{
    SxCalls c;
    SxRunner *runner;
    uint32_t window;
    uint32_t bar;
    uint32_t close_item;
    uint32_t list;
    uint32_t note;
} Tool;

static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_TIME_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_time_rows(t->runner, rows, ROWS_MAX);
    sx_calls_clear_rows(&t->c, t->list);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
}

static bool make_window(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    const int win_w = list_w + (2 * m);
    const int list_y = rh + m; /* the menu bar takes the first row */
    const int list_h = (LIST_ROWS * rh) + 2;
    const int note_y = list_y + list_h + SX_CALLS_GAP;
    const int win_h = note_y + rh + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Time & date");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), rh},
                              "SINTRAN's clock, as ndmonlib keeps it. Read only.");
    return t->bar != 0 && file != 0 && t->close_item != 0 && t->list != 0 && t->note != 0;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t);
    sx_calls_timer(&t->c, REFRESH_MS);
    SxCallsEvent ev;
    while (sx_calls_wait(&t->c, &ev)) /* false: the program is being stopped */
    {
        /* A timer's event names no window (wincall.c run_timers): it is let through. */
        if (ev.window != t->window && ev.kind != SX_WIN_EV_TIMER)
        {
            continue;
        }
        if (ev.kind == SX_WIN_EV_CLOSE ||
            (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
        {
            break;
        }
        if (ev.kind == SX_WIN_EV_TIMER)
        {
            refresh(t);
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
    SxRunner *r = host;
    Tool *t = (r != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t != NULL)
    {
        t->runner = r;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Time & date";
    tool_loop(t);
}

const SxNativeProgram *sx_time_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Time & date",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
