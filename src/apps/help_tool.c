/*
 * help_tool.c - the "SINTRAN help" window (see help_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "help_tool.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "sx_help.h"
#include "wincalls.h"

// clang-format off
enum
{
    LIST_ROWS = 20,   /* rows the list shows: with the field and the note, 25 rows in all */
    ROW_CHARS = 39,   /* a list row: 31 for the longest name, a space, the mark (7) */
    FOUND_MAX = 2048, /* entries a search can find (the help has about 700) */
    TEXT_MAX = 65536  /* one description */
};
// clang-format on

typedef struct
{
    SxCalls c;
    const SxHelp *help;
    uint32_t window;
    uint32_t field;
    uint32_t list;
    uint32_t area;
    uint32_t note;
    size_t found[FOUND_MAX];
    size_t count;
    size_t shown; /* entry whose description is in the area; (size_t)-1 none */
    char query[256];
} Help;

static void *help_create(SxProgram *p, void *host)
{
    (void)p;
    (void)host;
    Help *h = SDL_calloc(1, sizeof *h);
    if (h != NULL)
    {
        h->shown = (size_t)-1;
    }
    return h;
}

static void help_destroy(void *program)
{
    SDL_free(program);
}

/* The chosen row's description into the area (once a row). */
static void show(Help *h)
{
    const uint32_t row = sx_calls_get(&h->c, h->list, SX_WIN_PROP_VALUE);
    const size_t entry = (row != SX_WIN_NO_ROW && row < h->count) ? h->found[row] : (size_t)-1;
    if (entry == h->shown)
    {
        return;
    }
    h->shown = entry;
    static char text[TEXT_MAX]; /* one help window at a time (most = 1) */
    size_t n = 0;
    if (entry != (size_t)-1)
    {
        n = sx_help_describe(h->help, entry, SX_HELP_TOOL_DESC_CHARS - 1, text, sizeof text);
        n = SDL_min(n, sizeof text - 1);
    }
    (void)sx_calls_put_area(&h->c, h->area, (const uint8_t *)text, n);
}

/* The note: how many were found, and what the marks mean, or why the help file gave nothing. */
static void note(Help *h)
{
    char text[600];
    const char *why = sx_help_why(h->help);
    if (why[0] != '\0')
    {
        (void)snprintf(text, sizeof text, "%zu found. No descriptions: %s.", h->count, why);
    }
    else
    {
        (void)snprintf(text, sizeof text,
                       "%zu of %zu found. yes: sintranx carries it out; not yet: it does not.",
                       h->count, sx_help_count(h->help));
    }
    sx_calls_set_text(&h->c, h->note, text);
}

/* The list again for the search in the field; the first row chosen. */
static void search(Help *h)
{
    sx_calls_get_text(&h->c, h->field, h->query, sizeof h->query);
    h->count = sx_help_search(h->help, h->query, h->found, FOUND_MAX);
    sx_calls_clear_rows(&h->c, h->list);
    char row[128];
    for (size_t i = 0; i < h->count; i++)
    {
        (void)sx_help_row(sx_help_at(h->help, h->found[i]), row, sizeof row);
        sx_calls_add_row(&h->c, h->list, row);
    }
    if (h->count > 0)
    {
        (void)sx_calls_set(&h->c, h->list, SX_WIN_PROP_VALUE, 0);
    }
    show(h);
    note(h);
}

static bool make_window(Help *h)
{
    const int m = SX_CALLS_MARGIN;
    const int gap = SX_CALLS_GAP;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(ROW_CHARS);
    const int area_w = sx_calls_list_w(SX_HELP_TOOL_DESC_CHARS) + rh; /* + its scroll bar */
    const int list_h = (LIST_ROWS * rh) + 2;
    static const char LABEL[] = "Search:";
    const int label_w = sx_calls_label_w(LABEL);
    const int win_w = m + list_w + gap + area_w + m;
    const int list_y = m + SX_CALLS_LINE;
    const int note_y = list_y + list_h + gap;
    const int win_h = note_y + rh + m;
    h->window = sx_calls_open(&h->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "SINTRAN help");
    const uint32_t label =
        sx_calls_create(&h->c, SX_WIN_LABEL, h->window, (SxRect){m, m + 4, 0, 0}, LABEL);
    h->field = sx_calls_create(&h->c, SX_WIN_TEXT_FIELD, h->window,
                               (SxRect){m + label_w + gap, m, list_w - label_w - gap, 0}, "");
    h->list = sx_calls_create(&h->c, SX_WIN_LIST, h->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    h->area = sx_calls_create(&h->c, SX_WIN_TEXT_AREA, h->window,
                              (SxRect){m + list_w + gap, list_y, area_w, list_h}, "");
    h->note = sx_calls_create(&h->c, SX_WIN_LABEL, h->window,
                              (SxRect){m, note_y, win_w - (2 * m), rh}, "");
    if (h->window == 0 || label == 0 || h->field == 0 || h->list == 0 || h->area == 0 ||
        h->note == 0)
    {
        return false;
    }
    (void)sx_calls_set(&h->c, h->area, SX_WIN_PROP_READ_ONLY, 1);
    (void)sx_calls_set(&h->c, h->field, SX_WIN_PROP_KEYBOARD, 1);
    return true;
}

/* Esc. In the list or the description: back to the search field. In the field: the search
 * emptied, and when it is already empty the window closes (returns true). */
static bool escape(Help *h)
{
    if (sx_calls_get(&h->c, h->field, SX_WIN_PROP_KEYBOARD) == 0)
    {
        (void)sx_calls_set(&h->c, h->field, SX_WIN_PROP_KEYBOARD, 1);
        return false;
    }
    sx_calls_get_text(&h->c, h->field, h->query, sizeof h->query);
    if (h->query[0] == '\0')
    {
        return true;
    }
    sx_calls_set_text(&h->c, h->field, "");
    search(h);
    return false;
}

static void help_run(void *program, SxProgram *p)
{
    Help *h = program;
    h->c.w = sx_procs_win(p->procs);
    h->c.number = p->number;
    h->c.mem = sx_proc_memory(p->procs, p->number, &h->c.memory);
    h->c.who = "SINTRAN help";
    h->help = sx_help_shared();
    if (h->help == NULL || !make_window(h))
    {
        return; /* refused or out of memory; what was made goes with the program */
    }
    if (p->args[0] != '\0')
    {
        sx_calls_set_text(&h->c, h->field, p->args);
    }
    search(h);
    SxCallsEvent ev;
    bool done = false;
    while (!done && sx_calls_wait(&h->c, &ev))
    {
        switch (ev.kind)
        {
        case SX_WIN_EV_CLOSE:
            done = ev.window == h->window;
            break;
        case SX_WIN_EV_TEXT:
            if (ev.element == h->field)
            {
                search(h);
            }
            break;
        case SX_WIN_EV_VALUE:
            if (ev.element == h->list)
            {
                show(h);
            }
            break;
        case SX_WIN_EV_ENTER:
            if (ev.element == h->field && h->count > 0)
            {
                if (sx_calls_get(&h->c, h->list, SX_WIN_PROP_VALUE) == SX_WIN_NO_ROW)
                {
                    (void)sx_calls_set(&h->c, h->list, SX_WIN_PROP_VALUE, 0);
                }
                show(h);
                (void)sx_calls_set(&h->c, h->list, SX_WIN_PROP_KEYBOARD, 1);
            }
            break;
        case SX_WIN_EV_ROW:
            if (ev.element == h->list)
            {
                show(h);
                (void)sx_calls_set(&h->c, h->area, SX_WIN_PROP_KEYBOARD, 1);
            }
            break;
        case SX_WIN_EV_REFUSED:
            /* A key the element would not take: Esc in the field or the description. */
            if (ev.value == 033)
            {
                done = escape(h);
            }
            break;
        case SX_WIN_EV_KEY:
            if (ev.key == 0 && ev.character == 033)
            {
                done = escape(h);
            }
            break;
        default:
            break;
        }
    }
    sx_calls_close(&h->c, h->window);
}

const SxNativeProgram *sx_help_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "SintranHelp",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false,
                                        .create = help_create,
                                        .run = help_run,
                                        .destroy = help_destroy};
    return &ROW;
}
