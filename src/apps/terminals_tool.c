/*
 * terminals_tool.c - "Terminals", the window on the terminals (terminals_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "terminals_tool.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_device_records.h"
#include "mon_session.h"
#include "mon_terminal_types.h"
#include "users_tool.h"
#include "wincalls.h"

/* A row and the heading: number, user, type, where, background program, mode. */
#define ROW_FORMAT "%-7.7s %-12.12s %-34.34s %-7.7s %-6.6s %7.7s"

void sx_terminals_heading(char *out, size_t n)
{
    (void)snprintf(out, n, ROW_FORMAT, "Number", "User", "Type", "Where", "Bkgnd", "Mode");
}

typedef struct
{
    SxRunner *runner; /* to tell a terminal window from a network line */
    char (*rows)[SX_TERMINALS_ROW_MAX];
    size_t max;
    size_t n;
} RowsJob;

/* The session that has terminal number no; NULL none. */
static const MonSession *session_of(const MonSystem *sys, uint16_t no)
{
    for (const MonSession *m = sys->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == no)
        {
            return m;
        }
    }
    return NULL;
}

/* The background program's number of a terminal with no session: the BAKnn it was given
 * (MonSystem.background_terminal by nn - 1); 0 none. */
static unsigned background_kept(const MonSystem *sys, uint16_t no)
{
    for (unsigned i = 0; i < MON_BACKGROUND_MAX; i++)
    {
        if (sys->background_terminal[i] == no)
        {
            return i + 1u;
        }
    }
    return 0;
}

/* The type word and its VTM name; "not set" for 0, the number alone when the VTM file has no
 * name for it. */
static void type_text(int32_t type, char *out, size_t n)
{
    if (type == 0)
    {
        (void)snprintf(out, n, "not set");
        return;
    }
    const char *name = mon_vtm_name((int)type);
    if (name != NULL)
    {
        (void)snprintf(out, n, "%d %s", (int)type, name);
    }
    else
    {
        (void)snprintf(out, n, "%d", (int)type);
    }
}

/* On the kernel thread: one row for each terminal of the list. */
static int rows_call(void *arg)
{
    RowsJob *j = arg;
    const MonSystem *sys = mon_system();
    for (size_t i = 0; i < sys->terminal_count && j->n < j->max; i++)
    {
        const uint16_t no = sys->terminals[i];
        const MonSession *m = session_of(sys, no);
        char number[16];
        char type[48];
        char back[16] = ""; /* BAK and up to 10 digits: no cut a compiler can warn of */
        char mode[16];
        (void)snprintf(number, sizeof number, "%oB", (unsigned)no);
        /* the type and the mode belong to the terminal, not to who is logged in there: its
         * record in ndmonlib's logical-device database (mon_device_records.h) */
        const MonDeviceRecord *rec = mon_device_record(no);
        type_text((rec != NULL) ? rec->cttyp : 0, type, sizeof type);
        const char *where = "free";
        if (no == 1u)
        {
            where = "console";
        }
        else if (mon_terminal_is_tad(no))
        {
            where = "TAD";
        }
        else if (m != NULL)
        {
            /* run.h sx_runner_terminal_is_line: a session made by a network line (net/line.h),
             * otherwise a terminal window; it waits for nothing, so it is safe on this thread */
            where = sx_runner_terminal_is_line(j->runner, no) ? "line" : "window";
        }
        const unsigned bak = (m != NULL) ? m->background_no : background_kept(sys, no);
        if (bak != 0u)
        {
            (void)snprintf(back, sizeof back, "BAK%02u", bak);
        }
        if (rec != NULL)
        {
            (void)snprintf(mode, sizeof mode, "%oB", (unsigned)rec->mode);
        }
        else
        {
            (void)snprintf(mode, sizeof mode, "no record");
        }
        (void)snprintf(j->rows[j->n], SX_TERMINALS_ROW_MAX, ROW_FORMAT, number,
                       (m != NULL && m->logged_in) ? m->user : "", type, where, back, mode);
        j->n++;
    }
    return 0;
}

size_t sx_terminals_rows(SxRunner *r, char rows[][SX_TERMINALS_ROW_MAX], size_t max)
{
    RowsJob j = {r, rows, max, 0};
    if (r == NULL || rows == NULL ||
        sx_kernel_call(sx_runner_kernel(r), rows_call, &j, NULL) != 0)
    {
        return 0;
    }
    return j.n;
}

/* ---- the type: SET-TERMINAL-TYPE ---- */

/* The terminal's number as the command takes it, decimal (ndmonlib mon_command_line.c terminal_of;
 * lane 2 took 36 and 880, nd-lang docs/measurements/set-terminal-type-other-2026-12-09.md), from
 * the text the list shows (octal with a B, as SINTRAN prints it) or typed in decimal. */
static bool terminal_number(const char *text, unsigned long *no)
{
    const size_t len = strlen(text);
    if (len == 0 || len > 8)
    {
        return false;
    }
    const bool octal = text[len - 1] == 'B' || text[len - 1] == 'b';
    const size_t digits = octal ? len - 1 : len;
    if (digits == 0 || strspn(text, octal ? "01234567" : "0123456789") != digits)
    {
        return false;
    }
    *no = strtoul(text, NULL, octal ? 8 : 10);
    return true;
}

/* The type field may become one parameter: not empty, no separator, no control character. */
static bool one_parameter(const char *text)
{
    if (text[0] == 0)
    {
        return false;
    }
    for (const char *p = text; *p != 0; p++)
    {
        if (*p == ',' || *p == ' ' || (unsigned char)*p < 040u || *p == 0177)
        {
            return false;
        }
    }
    return true;
}

int sx_terminals_set_type(SxUsersDoor *d, const char *terminal, const char *type, char *why,
                          size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    unsigned long no = 0;
    if (terminal == NULL || !terminal_number(terminal, &no))
    {
        (void)snprintf(why, whyn, "Choose a terminal in the list, or type its number.");
        return -1;
    }
    if (type == NULL || !one_parameter(type))
    {
        (void)snprintf(why, whyn, "Type the terminal type: a number.");
        return -1;
    }
    char line[64];
    (void)snprintf(line, sizeof line, "SET-TERMINAL-TYPE %lu,%s", no, type);
    if (sx_users_door_line(d, line, why, whyn) != 0)
    {
        return -1; /* ndmonlib's text, as SINTRAN printed it */
    }
    (void)snprintf(why, whyn, "Terminal %s: type %s set.", terminal, type);
    return 0;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 80, /* a row (ROW_FORMAT) */
    LIST_ROWS = 14,
    ROWS_MAX = 256,
    REFRESH_MS = 2000
};
// clang-format on

typedef struct
{
    SxCalls c;
    SxRunner *runner;
    uint32_t window;
    uint32_t bar;        /* the menu bar: File */
    uint32_t close_item; /* File, Close: as the close box */
    uint32_t list;
    uint32_t terminal; /* the terminal field: a chosen row's number */
    uint32_t type;     /* the type field */
    uint32_t set;      /* the Set type button */
    uint32_t note;
    SxUsersDoor *door; /* the session SET-TERMINAL-TYPE runs in, as the tool's user */
    char rows[ROWS_MAX][SX_TERMINALS_ROW_MAX];
    size_t row_count;
} Tool;

/* Put the rows in the list again when they changed. */
static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_TERMINALS_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_terminals_rows(t->runner, rows, ROWS_MAX);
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

/* A row was chosen: its number into the terminal field. */
static void choose(Tool *t, uint32_t row)
{
    if (row < t->row_count)
    {
        /* the row starts with the number, then a space (ROW_FORMAT, at most 7 characters) */
        char number[16];
        size_t len = strcspn(t->rows[row], " ");
        len = (len < sizeof number) ? len : sizeof number - 1;
        memcpy(number, t->rows[row], len);
        number[len] = 0;
        sx_calls_set_text(&t->c, t->terminal, number);
    }
}

/* Set type: the fields through SET-TERMINAL-TYPE; the list first, then the note (users_tool.c
 * act: whoever waits on the note finds the list already new). */
static void set_type(Tool *t)
{
    char terminal[16] = "";
    char type[16] = "";
    char why[256] = "";
    sx_calls_get_text(&t->c, t->terminal, terminal, sizeof terminal);
    sx_calls_get_text(&t->c, t->type, type, sizeof type);
    (void)sx_terminals_set_type(t->door, terminal, type, why, sizeof why);
    refresh(t);
    sx_calls_set_text(&t->c, t->note, why);
}

static bool make_window(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const int m = SX_CALLS_MARGIN;
    const int rh = sx_calls_row_h();
    const int list_w = sx_calls_list_w(LIST_CHARS);
    const int win_w = list_w + (2 * m);
    /* the menu bar takes the first row (wincall.c: a bar made with height 0 is one row high) */
    const int head_y = rh + m;
    const int list_y = head_y + rh;
    const int list_h = (LIST_ROWS * rh) + 2;
    static const char TERMINAL_TEXT[] = "Terminal:";
    static const char TYPE_TEXT[] = "Type:";
    static const char SET_TEXT[] = "Set type";
    const int gap = SX_CALLS_GAP;
    const int fields_y = list_y + list_h + gap;
    const int field_w = sx_calls_list_w(8);
    const int terminal_x = m + sx_calls_label_w(TERMINAL_TEXT) + gap;
    const int type_lx = terminal_x + field_w + (2 * gap);
    const int type_x = type_lx + sx_calls_label_w(TYPE_TEXT) + gap;
    const int set_x = type_x + field_w + (2 * gap);
    const int note_y = fields_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + rh + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Terminals");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    char heading[SX_TERMINALS_ROW_MAX];
    sx_terminals_heading(heading, sizeof heading);
    const uint32_t head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                          (SxRect){m + 7, head_y, 0, 0}, heading);
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h},
                              "");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                              (SxRect){m, note_y, win_w - (2 * m), rh},
                              "Choose a terminal, type its type, Set type (SYSTEM sets any terminal).");
    const uint32_t terminal_label = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                                    (SxRect){m, fields_y + 4, 0, 0}, TERMINAL_TEXT);
    t->terminal = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                  (SxRect){terminal_x, fields_y, field_w, 0}, "");
    const uint32_t type_label = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                                (SxRect){type_lx, fields_y + 4, 0, 0}, TYPE_TEXT);
    t->type = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                              (SxRect){type_x, fields_y, field_w, 0}, "");
    t->set = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){set_x, fields_y, 0, 0},
                             SET_TEXT);
    return terminal_label != 0 && t->terminal != 0 && type_label != 0 && t->type != 0 &&
           t->set != 0 && t->bar != 0 && file != 0 && t->close_item != 0 && head != 0 && t->list != 0 &&
           t->note != 0;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    refresh(t);
    sx_calls_timer(&t->c, REFRESH_MS); /* log-ins and new windows show up */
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
        else if ((ev.kind == SX_WIN_EV_VALUE || ev.kind == SX_WIN_EV_ROW) && ev.element == t->list)
        {
            choose(t, ev.value);
        }
        else if ((ev.kind == SX_WIN_EV_CLICK && ev.element == t->set) ||
                 (ev.kind == SX_WIN_EV_ENTER && ev.element == t->type))
        {
            set_type(t);
        }
    }
    sx_calls_close(&t->c, t->window);
}

static void tool_destroy(void *program)
{
    Tool *t = program;
    if (t != NULL)
    {
        sx_users_door_close(t->door);
        SDL_free(t);
    }
}

static void *tool_create(SxProgram *p, void *host)
{
    SxRunner *r = host;
    Tool *t = (r != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t == NULL)
    {
        return NULL;
    }
    t->runner = r;
    t->door = sx_users_door_open(r, p->user, p->session);
    if (t->door == NULL)
    {
        tool_destroy(t);
        return NULL;
    }
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Terminals";
    tool_loop(t);
}

const SxNativeProgram *sx_terminals_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Terminals",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
