/*
 * vm_tool.c - "Virtual machines", SYSTEM's VM manager window (vm_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "vm_tool.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "editdialogs.h"
#include "run.h"
#include "vm_manager.h"
#include "wincalls.h"

size_t sx_vm_line_rows(const SxVmDef *d, char rows[][SX_VM_LINE_ROW_MAX], size_t max)
{
    size_t n = 0;
    if (d == NULL || rows == NULL)
    {
        return 0;
    }
    for (size_t i = 0; i < d->terminal_count && n < max; i++, n++)
    {
        (void)snprintf(rows[n], SX_VM_LINE_ROW_MAX, "Terminal line %-2u %-8s%s",
                       d->terminals[i].line, d->terminals[i].vt100 ? "VT100" : "TDV2200",
                       (i == 0) ? " (console)" : "");
    }
    for (size_t i = 0; i < d->hdlc_count && n < max; i++, n++)
    {
        char c[SX_VM_TEXT_MAX + 16];
        sx_vm_cable_text(&d->hdlc[i], c, sizeof c);
        (void)snprintf(rows[n], SX_VM_LINE_ROW_MAX, "HDLC line %u      cable %.70s",
                       d->hdlc[i].line, c);
    }
    for (size_t i = 0; i < d->ethernet_count && n < max; i++, n++)
    {
        (void)snprintf(rows[n], SX_VM_LINE_ROW_MAX, "Ethernet card %u  switch %s", (unsigned)i,
                       d->ethernet[i]);
    }
    if (d->ethernet_count == 0 && n < max)
    {
        (void)snprintf(rows[n++], SX_VM_LINE_ROW_MAX, "Ethernet         none");
    }
    return n;
}

/* ---- the window ---- */

// clang-format off
enum
{
    WIN_W = 900, WIN_H = 600,
    M = 12,
    HEAD_Y = 8, LIST_Y = 30, LIST_W = 876, LIST_H = 130,
    FORM_Y = 172, FIELD_STEP = 30, LABEL_W = 172, FIELD_W = 260, COLUMN_W = 444,
    BUTTONS_Y = 360, BUTTON_W = 104, BUTTON_GAP = 8,
    NOTE_Y = 398,
    LINES_HEAD_Y = 430, LINES_Y = 452, LINES_H = 136,
    ROWS_MAX = SX_VM_COUNT_MAX, LINES_MAX = 32,
    REFRESH_MS = 2000
};
// clang-format on

/* The form's field labels, in SxVmField order. */
static const char *const LABELS[SX_VM_F_COUNT] = {
    "Name:",      "Kind:", "CPU no:",   "Memory Kw:", "Disks:", "Boot:",
    "Terminals:", "HDLC:", "Ethernet:", "Start:",     "Stop:",  "Comment:"};

typedef enum
{
    B_NEW = 0,
    B_EDIT,
    B_SAVE,
    B_DELETE,
    B_START,
    B_STOP,
    B_COUNT
} Button;

static const char *const BUTTON_TEXT[B_COUNT] = {"New",    "Edit",  "Save",
                                                 "Delete", "Start", "Stop"};

typedef struct
{
    SxCalls c;
    SxRunner *runner;
    char user[SX_PROC_USER_MAX + 1]; /* as SxProgram.user, so the copy is whole */
    uint32_t window;
    uint32_t list;
    uint32_t field[SX_VM_F_COUNT];
    uint32_t button[B_COUNT];
    uint32_t note;
    uint32_t close_item;            /* File, Close: as the close box */
    uint32_t machine_item[B_COUNT]; /* Machine: an item a button, the same action */
    uint32_t lines_head;
    uint32_t lines;
    char rows[ROWS_MAX][SX_VM_ROW_MAX];
    size_t row_count;
    uint32_t chosen;                     /* the list's chosen row; ROWS_MAX none */
    char editing[SX_VM_NAME_MAX + 1];    /* the machine in the form; "" a new one */
    char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX];
} Tool;

static const char *root_of(const Tool *t)
{
    return sx_runner_root(t->runner);
}

/* The machine name in a list row: up to the first blank. */
static void row_name(const char *row, char *name, size_t n)
{
    const size_t len = strcspn(row, " ");
    (void)snprintf(name, n, "%.*s", (int)len, row);
}

/* The chosen machine's name into name; false when no row is chosen. */
static bool chosen_name(const Tool *t, char *name, size_t n)
{
    if (t->chosen >= t->row_count)
    {
        return false;
    }
    row_name(t->rows[t->chosen], name, n);
    return true;
}

/* The console and terminals area for the chosen machine. */
static void show_lines(Tool *t)
{
    sx_calls_clear_rows(&t->c, t->lines);
    char name[SX_VM_NAME_MAX + 1];
    SxVmDef d;
    char why[256] = "";
    if (!chosen_name(t, name, sizeof name) ||
        sx_vm_load(root_of(t), name, &d, why, sizeof why) != 0)
    {
        sx_calls_set_text(&t->c, t->lines_head, "Console and terminals: choose a machine.");
        return;
    }
    char head[160];
    (void)snprintf(head, sizeof head, "Console and terminals of %s - %s", d.name,
                   SX_VM_NO_ENGINE);
    sx_calls_set_text(&t->c, t->lines_head, head);
    static char rows[LINES_MAX][SX_VM_LINE_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_vm_line_rows(&d, rows, LINES_MAX);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->lines, rows[i]);
    }
}

/* Put the rows in the list again when they changed. */
static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_VM_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_vm_rows(root_of(t), rows, ROWS_MAX);
    if (n == t->row_count && memcmp(rows, t->rows, n * sizeof rows[0]) == 0)
    {
        return;
    }
    memcpy(t->rows, rows, n * sizeof rows[0]);
    t->row_count = n;
    t->chosen = ROWS_MAX;
    sx_calls_clear_rows(&t->c, t->list);
    for (size_t i = 0; i < n; i++)
    {
        sx_calls_add_row(&t->c, t->list, rows[i]);
    }
    show_lines(t);
}

/* The form's fields from values. */
static void put_form(Tool *t)
{
    for (int f = 0; f < SX_VM_F_COUNT; f++)
    {
        sx_calls_set_text(&t->c, t->field[f], t->values[f]);
    }
}

static void note(Tool *t, const char *text)
{
    sx_calls_set_text(&t->c, t->note, text);
}

static void press(Tool *t, Button b)
{
    char name[SX_VM_NAME_MAX + 1] = "";
    static char out[8192];
    const bool have = chosen_name(t, name, sizeof name);
    out[0] = '\0';
    switch (b)
    {
    case B_NEW:
        memset(t->values, 0, sizeof t->values);
        (void)snprintf(t->values[SX_VM_F_KIND], SX_VM_FIELD_MAX, "SINTRAN-ND100");
        t->editing[0] = '\0';
        put_form(t);
        note(t, "A new machine: fill in the fields and press Save.");
        return;
    case B_EDIT:
    {
        SxVmDef d;
        if (!have)
        {
            note(t, "Choose a machine in the list first.");
            return;
        }
        if (sx_vm_load(root_of(t), name, &d, out, sizeof out) != 0)
        {
            note(t, out);
            return;
        }
        sx_vm_fields(&d, t->values);
        (void)snprintf(t->editing, sizeof t->editing, "%s", d.name);
        put_form(t);
        (void)snprintf(out, sizeof out, "Editing %s: change the fields and press Save.", d.name);
        note(t, out);
        return;
    }
    case B_SAVE:
    {
        static char text[SX_VM_FILE_MAX + 1024];
        for (int f = 0; f < SX_VM_F_COUNT; f++)
        {
            sx_calls_get_text(&t->c, t->field[f], t->values[f], SX_VM_FIELD_MAX);
        }
        if (sx_vm_form_text(t->values, text, sizeof text) < 0)
        {
            note(t, "not saved: the fields do not fit in one definition file");
            return;
        }
        const bool fresh = t->editing[0] == '\0';
        const int rc = sx_vm_act(root_of(t), t->user, fresh ? "create" : "edit", t->editing,
                                 text, out, sizeof out);
        if (rc == 0)
        {
            SxVmDef d;
            char why[256];
            if (sx_vm_text(text, strlen(text), &d, why, sizeof why) == 0)
            {
                (void)snprintf(t->editing, sizeof t->editing, "%s", d.name);
            }
        }
        note(t, out);
        refresh(t);
        return;
    }
    case B_DELETE:
    {
        if (!have)
        {
            note(t, "Choose a machine in the list first.");
            return;
        }
        static const char *const ASK[3] = {"Delete", "Cancel", NULL};
        char q[160];
        (void)snprintf(q, sizeof q,
                       "Delete machine %s? Its definition file goes; its disk images are kept.",
                       name);
        if (sx_dlg_ask(&t->c, "Delete a machine", q, ASK) != 0)
        {
            (void)snprintf(out, sizeof out, "%s: not deleted.", name);
        }
        else
        {
            (void)sx_vm_act(root_of(t), t->user, "delete", name, "", out, sizeof out);
        }
        note(t, out);
        refresh(t);
        return;
    }
    case B_START:
    case B_STOP:
        if (!have)
        {
            note(t, "Choose a machine in the list first.");
            return;
        }
        (void)sx_vm_act(root_of(t), t->user, (b == B_START) ? "start" : "stop", name, "", out,
                        sizeof out);
        note(t, out);
        return;
    default:
        return;
    }
}

/* The menu bar: File (Close) and Machine (an item for each button, in the buttons' order). It
 * lies along the top of the content and is one row high (wincall.c: a bar made with height 0), so
 * every other element is placed that much lower (top in make_window). */
static bool make_menus(Tool *t)
{
    static const SxRect NONE = {0, 0, 0, 0};
    const uint32_t bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, bar, NONE, "File");
    const uint32_t machine = sx_calls_create(&t->c, SX_WIN_MENU, bar, NONE, "Machine");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    bool ok = bar != 0 && file != 0 && machine != 0 && t->close_item != 0;
    for (int b = 0; b < B_COUNT; b++)
    {
        t->machine_item[b] = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, machine, NONE,
                                             BUTTON_TEXT[b]);
        ok = ok && t->machine_item[b] != 0;
    }
    return ok && (int)sx_calls_get(&t->c, bar, SX_WIN_PROP_H) == sx_calls_row_h();
}

/* Make the window; false when a part of it was refused. */
static bool make_window(Tool *t)
{
    const int top = sx_calls_row_h(); /* the menu bar's row */
    t->window = sx_calls_open(&t->c, WIN_W, WIN_H + top, SX_WIN_FLAG_MINIMISE,
                              "Virtual machines");
    if (t->window == 0 || !make_menus(t))
    {
        return false;
    }
    bool ok = true;
    ok = ok && sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){M, top + HEAD_Y, 0, 0},
                               "Name             Kind                State") != 0;
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){M, top + LIST_Y, LIST_W, LIST_H},
                              "");
    ok = ok && t->list != 0;
    for (int f = 0; f < SX_VM_F_COUNT; f++)
    {
        const int column = f / 6;
        const int x = M + column * COLUMN_W;
        const int y = top + FORM_Y + (f % 6) * FIELD_STEP;
        ok = ok && sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){x, y + 4, LABEL_W, 0},
                                   LABELS[f]) != 0;
        t->field[f] = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window,
                                      (SxRect){x + LABEL_W, y, FIELD_W, 0}, "");
        ok = ok && t->field[f] != 0;
    }
    for (int b = 0; b < B_COUNT; b++)
    {
        const int x = M + b * (BUTTON_W + BUTTON_GAP);
        t->button[b] = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                       (SxRect){x, top + BUTTONS_Y, BUTTON_W, 0}, BUTTON_TEXT[b]);
        ok = ok && t->button[b] != 0;
    }
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){M, top + NOTE_Y, 0, 0},
                              "Choose a machine, or press New.");
    t->lines_head = sx_calls_create(&t->c, SX_WIN_LABEL, t->window,
                                    (SxRect){M, top + LINES_HEAD_Y, 0, 0}, "");
    t->lines = sx_calls_create(&t->c, SX_WIN_LIST, t->window,
                               (SxRect){M, top + LINES_Y, LIST_W, LINES_H}, "");
    return ok && t->note != 0 && t->lines_head != 0 && t->lines != 0;
}

static void tool_loop(Tool *t)
{
    if (!make_window(t))
    {
        return; /* refused; what was made is released with the program */
    }
    t->chosen = ROWS_MAX;
    t->row_count = (size_t)-1; /* the first refresh always fills the list */
    refresh(t);
    press(t, B_NEW);
    note(t, "Choose a machine, or fill in the form and press Save.");
    sx_calls_timer(&t->c, REFRESH_MS); /* machines made through MCP show up too */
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
            t->chosen = (ev.value < t->row_count) ? ev.value : ROWS_MAX;
            show_lines(t);
            if (ev.kind == SX_WIN_EV_ROW)
            {
                press(t, B_EDIT); /* a double press edits */
            }
        }
        for (int b = 0; ev.kind == SX_WIN_EV_CLICK && b < B_COUNT; b++)
        {
            if (ev.element == t->button[b] || ev.element == t->machine_item[b])
            {
                press(t, (Button)b);
            }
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
    SxRunner *r = host;
    Tool *t = (r != NULL) ? SDL_calloc(1, sizeof *t) : NULL;
    if (t == NULL)
    {
        return NULL;
    }
    t->runner = r;
    (void)snprintf(t->user, sizeof t->user, "%s", p->user);
    return t;
}

static void tool_run(void *program, SxProgram *p)
{
    Tool *t = program;
    t->c.w = sx_procs_win(p->procs);
    t->c.number = p->number;
    t->c.mem = sx_proc_memory(p->procs, p->number, &t->c.memory);
    t->c.who = "Virtual machines";
    t->c.box_flags = SX_WIN_FLAG_SYSTEM; /* its question in the system's box, with its band */
    tool_loop(t);
}

const SxNativeProgram *sx_vm_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Virtual machines",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = true, /* it changes the whole system */
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
