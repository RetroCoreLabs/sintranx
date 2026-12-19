/*
 * drives_tool.c - "Disc drives", the window that changes floppies and disc images (drives_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "drives_tool.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "sx_discs.h"
#include "wincalls.h"

/* ---- the drives, on the kernel thread ---- */

typedef struct
{
    const char *action;
    const char *device;
    int unit;
    const char *image;
    char *out;
    size_t outn;
} DiscRequest;

static int disc_call(void *arg)
{
    DiscRequest *r = arg;
    if (strcmp(r->action, "list") == 0)
    {
        return sx_discs_text(r->out, r->outn);
    }
    if (strcmp(r->action, "mount") == 0)
    {
        if (sx_disc_mount(r->device, r->unit, r->image, r->out, r->outn) != 0)
        {
            return -1;
        }
        (void)snprintf(r->out, r->outn, "%s unit %d: %s mounted", r->device, r->unit, r->image);
        return 0;
    }
    if (strcmp(r->action, "unmount") == 0)
    {
        if (sx_disc_unmount(r->device, r->unit, r->out, r->outn) != 0)
        {
            return -1;
        }
        (void)snprintf(r->out, r->outn, "%s unit %d: the image is taken out", r->device, r->unit);
        return 0;
    }
    (void)snprintf(r->out, r->outn, "no disc action %s", r->action);
    return -1;
}

int sx_drives_call(SxRunner *r, const char *action, const char *device, int unit, const char *image, char *out,
                   size_t outn)
{
    if (out == NULL || outn == 0u)
    {
        return -1;
    }
    if (action == NULL || ((strcmp(action, "mount") == 0 || strcmp(action, "unmount") == 0) && device == NULL) ||
        (strcmp(action, "mount") == 0 && image == NULL))
    {
        (void)snprintf(out, outn, "%s", "a disc action needs its device, unit and image");
        return -1;
    }
    DiscRequest q = {.action = action, .device = device, .unit = unit, .image = image, .out = out, .outn = outn};
    int rc = -1;
    SxKernel *k = (r != NULL) ? sx_runner_kernel(r) : NULL;
    if (k == NULL || sx_kernel_call(k, disc_call, &q, &rc) != 0)
    {
        (void)snprintf(out, outn, "%s", "the kernel is not running");
        return -1;
    }
    return rc;
}

/* ---- the rows ---- */

int sx_drives_row_unit(const char *row, char *device, size_t device_max, int *unit)
{
    const char *sp = strstr(row, " UNIT ");
    if (sp == NULL || sp == row || (size_t)(sp - row) >= device_max)
    {
        return -1;
    }
    const char *u = sp + 6;
    if (*u < '0' || *u > '9')
    {
        return -1;
    }
    memcpy(device, row, (size_t)(sp - row));
    device[sp - row] = '\0';
    *unit = (int)strtol(u, NULL, 10);
    return 0;
}

size_t sx_drives_rows(SxRunner *r, char rows[][SX_DRIVES_ROW_MAX], size_t max)
{
    static char text[SX_DISC_MOUNTS_MAX * SX_DRIVES_ROW_MAX];
    if (rows == NULL || max < SX_DISC_FLOPPY_UNITS || sx_drives_call(r, "list", NULL, 0, NULL, text, sizeof text) != 0)
    {
        return 0;
    }
    /* sx_discs_text: one line a unit with an image, "\n" between them; "no disc images mounted" for none */
    char lines[SX_DISC_MOUNTS_MAX][SX_DRIVES_ROW_MAX];
    size_t n_lines = 0;
    for (char *p = text; *p != '\0' && n_lines < SX_DISC_MOUNTS_MAX;)
    {
        const size_t len = strcspn(p, "\n");
        char device[32];
        int unit = 0;
        (void)snprintf(lines[n_lines], SX_DRIVES_ROW_MAX, "%.*s", (int)len, p);
        if (sx_drives_row_unit(lines[n_lines], device, sizeof device, &unit) == 0)
        {
            n_lines++;
        }
        p += len;
        p += (*p == '\n') ? 1 : 0;
    }
    size_t n = 0;
    bool used[SX_DISC_MOUNTS_MAX] = {false};
    for (int u = 0; u < SX_DISC_FLOPPY_UNITS && n < max; u++)
    {
        char want[48];
        (void)snprintf(want, sizeof want, "%s UNIT %d ", SX_DISC_FLOPPY, u);
        bool found = false;
        for (size_t i = 0; i < n_lines && !found; i++)
        {
            if (strncmp(lines[i], want, strlen(want)) == 0)
            {
                memcpy(rows[n++], lines[i], SX_DRIVES_ROW_MAX); /* the same size, NUL ended */
                used[i] = true;
                found = true;
            }
        }
        if (!found)
        {
            (void)snprintf(rows[n++], SX_DRIVES_ROW_MAX, "%s UNIT %d : empty", SX_DISC_FLOPPY, u);
        }
    }
    for (size_t i = 0; i < n_lines && n < max; i++)
    {
        if (!used[i])
        {
            memcpy(rows[n++], lines[i], SX_DRIVES_ROW_MAX); /* the same size, NUL ended */
        }
    }
    return n;
}

/* ---- the window ---- */

// clang-format off
enum
{
    LIST_CHARS = 90,
    LIST_ROWS = 8,
    ROWS_MAX = SX_DISC_MOUNTS_MAX + SX_DISC_FLOPPY_UNITS,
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
    uint32_t device; /* the device field: a chosen row's device */
    uint32_t unit;   /* the unit field */
    uint32_t image;  /* the image field: the path of an image file on the host */
    uint32_t put_in;
    uint32_t take_out;
    uint32_t note;
    char rows[ROWS_MAX][SX_DRIVES_ROW_MAX];
    size_t row_count;
} Tool;

/* Put the rows in the list again when they changed (a floppy changed over MCP shows up too). */
static void refresh(Tool *t)
{
    static char rows[ROWS_MAX][SX_DRIVES_ROW_MAX]; /* the tool runs once at a time (most = 1) */
    const size_t n = sx_drives_rows(t->runner, rows, ROWS_MAX);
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

/* A row was chosen: its device and unit into the fields. */
static void choose(Tool *t, uint32_t row)
{
    char device[32];
    int unit = 0;
    if (row < t->row_count && sx_drives_row_unit(t->rows[row], device, sizeof device, &unit) == 0)
    {
        char u[16];
        (void)snprintf(u, sizeof u, "%d", unit);
        sx_calls_set_text(&t->c, t->device, device);
        sx_calls_set_text(&t->c, t->unit, u);
    }
}

/* The unit field as a number. false when it is not one. */
static bool unit_of(const char *text, int *unit)
{
    if (text[0] == '\0' || strspn(text, "0123456789") != strlen(text) || strlen(text) > 3u)
    {
        return false;
    }
    *unit = (int)strtol(text, NULL, 10);
    return true;
}

/* Put in or Take out: the fields through sx_drives_call; the list first, then the note. */
static void act(Tool *t, bool put_in)
{
    char device[32] = "";
    char unit_text[16] = "";
    char image[512] = "";
    char why[700] = "";
    int unit = 0;
    sx_calls_get_text(&t->c, t->device, device, sizeof device);
    sx_calls_get_text(&t->c, t->unit, unit_text, sizeof unit_text);
    sx_calls_get_text(&t->c, t->image, image, sizeof image);
    if (device[0] == '\0' || !unit_of(unit_text, &unit))
    {
        (void)snprintf(why, sizeof why, "Choose a drive in the list, or type its device and unit.");
    }
    else if (put_in && image[0] == '\0')
    {
        (void)snprintf(why, sizeof why, "Type the path of the image file.");
    }
    else
    {
        (void)sx_drives_call(t->runner, put_in ? "mount" : "unmount", device, unit, image, why, sizeof why);
    }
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
    const int list_y = rh + m; /* the menu bar takes the first row */
    const int list_h = (LIST_ROWS * rh) + 2;
    static const char DEVICE_TEXT[] = "Device:";
    static const char UNIT_TEXT[] = "Unit:";
    static const char IMAGE_TEXT[] = "Image:";
    const int gap = SX_CALLS_GAP;
    const int row1_y = list_y + list_h + gap;
    const int device_x = m + sx_calls_label_w(IMAGE_TEXT) + gap;
    const int device_w = sx_calls_list_w(16);
    const int unit_lx = device_x + device_w + (2 * gap);
    const int unit_x = unit_lx + sx_calls_label_w(UNIT_TEXT) + gap;
    const int unit_w = sx_calls_list_w(4);
    const int row2_y = row1_y + SX_CALLS_LINE + 4;
    const int image_w = list_w - (device_x - m);
    const int row3_y = row2_y + SX_CALLS_LINE + 4;
    const int note_y = row3_y + SX_CALLS_LINE + 4;
    const int win_h = note_y + rh + m;
    t->window = sx_calls_open(&t->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Disc drives");
    if (t->window == 0)
    {
        return false;
    }
    t->bar = sx_calls_create(&t->c, SX_WIN_MENU_BAR, t->window, NONE, "");
    const uint32_t file = sx_calls_create(&t->c, SX_WIN_MENU, t->bar, NONE, "File");
    t->close_item = sx_calls_create(&t->c, SX_WIN_MENU_ITEM, file, NONE, "Close");
    t->list = sx_calls_create(&t->c, SX_WIN_LIST, t->window, (SxRect){m, list_y, list_w, list_h}, "");
    const uint32_t device_label =
        sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){m, row1_y + 4, 0, 0}, DEVICE_TEXT);
    t->device = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window, (SxRect){device_x, row1_y, device_w, 0}, "");
    const uint32_t unit_label =
        sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){unit_lx, row1_y + 4, 0, 0}, UNIT_TEXT);
    t->unit = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window, (SxRect){unit_x, row1_y, unit_w, 0}, "");
    const uint32_t image_label =
        sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){m, row2_y + 4, 0, 0}, IMAGE_TEXT);
    t->image = sx_calls_create(&t->c, SX_WIN_TEXT_FIELD, t->window, (SxRect){device_x, row2_y, image_w, 0}, "");
    t->put_in = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window, (SxRect){device_x, row3_y, 0, 0}, "Put in");
    t->take_out = sx_calls_create(&t->c, SX_WIN_BUTTON, t->window,
                                  (SxRect){device_x + sx_calls_list_w(10), row3_y, 0, 0}, "Take out");
    t->note = sx_calls_create(&t->c, SX_WIN_LABEL, t->window, (SxRect){m, note_y, win_w - (2 * m), rh},
                              "Choose a drive, type the image's path, Put in. RELEASE-DIRECTORY before Take out.");
    return t->bar != 0 && file != 0 && t->close_item != 0 && t->list != 0 && device_label != 0 && t->device != 0 &&
           unit_label != 0 && t->unit != 0 && image_label != 0 && t->image != 0 && t->put_in != 0 &&
           t->take_out != 0 && t->note != 0;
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
        if (ev.kind == SX_WIN_EV_CLOSE || (ev.kind == SX_WIN_EV_CLICK && ev.element == t->close_item))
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
        else if ((ev.kind == SX_WIN_EV_CLICK && ev.element == t->put_in) ||
                 (ev.kind == SX_WIN_EV_ENTER && ev.element == t->image))
        {
            act(t, true);
        }
        else if (ev.kind == SX_WIN_EV_CLICK && ev.element == t->take_out)
        {
            act(t, false);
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
    t->c.who = "Disc drives";
    tool_loop(t);
}

const SxNativeProgram *sx_drives_tool_program(void)
{
    static const SxNativeProgram ROW = {.name = "Disc drives",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .create = tool_create,
                                        .run = tool_run,
                                        .destroy = tool_destroy};
    return &ROW;
}
