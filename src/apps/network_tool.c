/*
 * network_tool.c - "Network", the read-only window on the XMSG network (network_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "network_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_session.h"
#include "mon_xmsg.h"
#include "wincalls.h"

typedef struct
{
    char (*rows)[SX_NETWORK_ROW_MAX];
    size_t max;
    size_t n;
} RowsJob;

static void add(RowsJob *j, const char *text)
{
    if (j->n < j->max)
    {
        (void)snprintf(j->rows[j->n++], SX_NETWORK_ROW_MAX, "%.*s",
                       SX_NETWORK_ROW_MAX - 1, text); /* a longer line is cut at the row */
    }
}

/* On the kernel thread: ndmonlib's XMSG records. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    const MonSystem *sys = mon_system();
    char line[SX_NETWORK_ROW_MAX];
    if (sys->xmsg_system_number != 0u)
    {
        (void)snprintf(line, sizeof line, "System number: %u", (unsigned)sys->xmsg_system_number);
    }
    else
    {
        (void)snprintf(line, sizeof line, "System number: not given");
    }
    add(j, line);
    (void)snprintf(line, sizeof line, "System name:   %s",
                   (sys->xmsg_system_name[0] != '\0') ? sys->xmsg_system_name : "none");
    add(j, line);
    (void)snprintf(line, sizeof line, "XMSG:          %s, started %u time%s",
                   (sys->xmsg != NULL) ? "running" : "not running", (unsigned)sys->xmsg_starts,
                   (sys->xmsg_starts == 1u) ? "" : "s");
    add(j, line);
    add(j, "");
    add(j, "Remote systems (XROUT):");
    MonXroutNet *net = (sys->xmsg != NULL) ? mon_xmsg_xrout_net(sys->xmsg) : NULL;
    size_t remotes = 0;
    for (size_t i = 0; net != NULL && i < MON_XROUT_REMOTES; i++)
    {
        const MonXroutRemote *r = &net->remotes[i];
        if (r->used == 0u)
        {
            continue;
        }
        (void)snprintf(line, sizeof line, "  %-16.*s number %u%s", (int)r->len,
                       (const char *)r->name, (unsigned)r->number,
                       r->is_friend ? ", friend system" : "");
        add(j, line);
        remotes++;
    }
    if (remotes == 0u)
    {
        add(j, "  none");
    }
    add(j, "Routes (XROUT):");
    size_t routes = 0;
    for (size_t i = 0; net != NULL && i < MON_XROUT_ROUTES; i++)
    {
        const MonXroutRoute *r = &net->routes[i];
        if (r->used == 0u)
        {
            continue;
        }
        (void)snprintf(line, sizeof line, "  system %u via system %u", (unsigned)r->system,
                       (unsigned)r->via);
        add(j, line);
        routes++;
    }
    if (routes == 0u)
    {
        add(j, "  none");
    }
    return 0;
}

size_t sx_network_rows(const SxNetworkHost *h, char rows[][SX_NETWORK_ROW_MAX], size_t max)
{
    if (h == NULL || h->runner == NULL || rows == NULL)
    {
        return 0;
    }
    RowsJob j = {rows, max, 0};
    if (sx_kernel_call(sx_runner_kernel(h->runner), rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    /* the link, in the host's words, after the system lines (before the XROUT tables) */
    char link[2048] = "No link code in this build.";
    if (h->link_text != NULL)
    {
        h->link_text(h->ctx, link, sizeof link);
    }
    char rest[16][SX_NETWORK_ROW_MAX];
    size_t keep = (j.n > 3u) ? j.n - 3u : 0u;
    if (keep > 16u)
    {
        keep = 16u;
    }
    memcpy(rest, rows + 3, keep * sizeof rows[0]);
    j.n = (j.n < 3u) ? j.n : 3u;
    add(&j, "");
    char *save = NULL;
    for (char *t = SDL_strtok_r(link, "\n", &save); t != NULL; t = SDL_strtok_r(NULL, "\n", &save))
    {
        char line[SX_NETWORK_ROW_MAX];
        (void)snprintf(line, sizeof line, "%s", t);
        add(&j, line);
    }
    for (size_t i = 0; i < keep; i++)
    {
        add(&j, rest[i]);
    }
    return j.n;
}

int sx_network_text(const SxNetworkHost *h, char *out, size_t n)
{
    if (out == NULL || n == 0u)
    {
        return -1;
    }
    static char rows[64][SX_NETWORK_ROW_MAX]; /* MCP tool calls run one at a time */
    const size_t c = sx_network_rows(h, rows, 64);
    if (c == 0u)
    {
        (void)snprintf(out, n, "the network records could not be read");
        return -1;
    }
    size_t at = 0;
    out[0] = '\0';
    for (size_t i = 0; i < c && at + 1u < n; i++)
    {
        const int w = snprintf(out + at, n - at, "%s\n", rows[i]);
        at += (w > 0) ? (size_t)w : 0u;
        if (at >= n)
        {
            at = n - 1u;
        }
    }
    return 0;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 72,
    LIST_ROWS = 18,
    ROWS_MAX = 64,
    REFRESH_MS = 2000
};
// clang-format on

typedef struct
{
    SxCalls c;
    const SxNetworkHost *host;
    uint32_t window;
    uint32_t bar;
    uint32_t close_item;
    uint32_t list;
    uint32_t note;
    char rows[ROWS_MAX][SX_NETWORK_ROW_MAX];
    size_t row_count;
} Tool;

static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_NETWORK_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_network_rows(t->host, rows, ROWS_MAX);
    if (n == t->row_count && memcmp(rows, t->rows, n * sizeof rows[0]) == 0)
    {
        return;
    }
    memcpy(t->rows, rows, n * sizeof rows[0]);
    t->row_count = n;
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
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Network");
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
                              "Read only. Settings: SINTRANX/settings/XMSG.json in the root.");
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
    const SxNetworkHost *h = host;
    Tool *t = (h != NULL && h->runner != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t != NULL)
    {
        t->host = h;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Network";
    tool_loop(t);
}

const SxNativeProgram *sx_network_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Network",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
