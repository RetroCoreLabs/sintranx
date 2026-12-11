/*
 * control_panel.c - the Control Panel window (see control_panel.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "control_panel.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "wincalls.h"

/* The areas of PLAN J1. Users, Services and Keyboard are today's tools, opened through their
 * start menu rows; the others have no window yet. */
static const SxControlPanelArea AREAS[SX_CONTROL_PANEL_AREAS] = {
    {"Directories & images", NULL}, {"Network", NULL},  {"Users", "Users"},
    {"Services", "Services"},       {"Terminals", NULL}, {"Printers", NULL},
    {"Desktop", NULL},              {"Time & date", NULL}, {"Keyboard", "Keyboard keys"},
    {"Sound", NULL}};

const SxControlPanelArea *sx_control_panel_areas(void)
{
    return AREAS;
}

int sx_control_panel_press(const SxControlPanelHost *host, size_t area, char *out, size_t outn)
{
    if (area >= SX_CONTROL_PANEL_AREAS)
    {
        (void)snprintf(out, outn, "No such area.");
        return -1;
    }
    const SxControlPanelArea *a = &AREAS[area];
    if (a->row == NULL)
    {
        (void)snprintf(out, outn, "%s: not built yet.", a->label);
        return -1;
    }
    if (host == NULL || host->open_row == NULL)
    {
        (void)snprintf(out, outn, "%s: cannot be opened here.", a->label);
        return -1;
    }
    char why[200] = "";
    if (host->open_row(host->ctx, a->row, why, sizeof why) != 0)
    {
        (void)snprintf(out, outn, "%s: refused: %s", a->label, why);
        return -1;
    }
    (void)snprintf(out, outn, "%s: opened.", a->label);
    return 0;
}

// clang-format off
enum
{
    COLUMNS = 5,
    BUTTON_W = 168, /* "Directories & images" whole at the tool font */
    BUTTON_H = 56,
    WIN_W = (2 * SX_CALLS_MARGIN) + (COLUMNS * BUTTON_W) + ((COLUMNS - 1) * SX_CALLS_GAP),
    NOTE_Y = SX_CALLS_MARGIN + (2 * BUTTON_H) + (2 * SX_CALLS_GAP),
};
// clang-format on

typedef struct
{
    SxCalls c;
    const SxControlPanelHost *host;
    uint32_t window;
    uint32_t button[SX_CONTROL_PANEL_AREAS];
    uint32_t note;
} Panel;

static void *panel_create(SxProgram *p, void *host)
{
    (void)p;
    Panel *panel = SDL_calloc(1, sizeof *panel);
    if (panel != NULL)
    {
        panel->host = host;
    }
    return panel;
}

static void panel_destroy(void *program)
{
    SDL_free(program);
}

static bool make_window(Panel *panel)
{
    const int rh = sx_calls_row_h();
    const int win_h = NOTE_Y + rh + SX_CALLS_MARGIN;
    panel->window = sx_calls_open(&panel->c, WIN_W, win_h, SX_WIN_FLAG_MINIMISE, "Control Panel");
    if (panel->window == 0)
    {
        return false;
    }
    for (size_t i = 0; i < SX_CONTROL_PANEL_AREAS; i++)
    {
        const int col = (int)(i % COLUMNS);
        const int row = (int)(i / COLUMNS);
        const SxRect r = {SX_CALLS_MARGIN + (col * (BUTTON_W + SX_CALLS_GAP)),
                          SX_CALLS_MARGIN + (row * (BUTTON_H + SX_CALLS_GAP)), BUTTON_W, BUTTON_H};
        panel->button[i] = sx_calls_create(&panel->c, SX_WIN_BUTTON, panel->window, r,
                                           AREAS[i].label);
    }
    panel->note = sx_calls_create(&panel->c, SX_WIN_LABEL, panel->window,
                                  (SxRect){SX_CALLS_MARGIN, NOTE_Y, WIN_W - (2 * SX_CALLS_MARGIN),
                                           rh},
                                  "Choose an area.");
    return panel->note != 0;
}

static void panel_run(void *program, SxProgram *p)
{
    Panel *panel = program;
    panel->c.w = sx_procs_win(p->procs);
    panel->c.number = p->number;
    panel->c.mem = sx_proc_memory(p->procs, p->number, &panel->c.memory);
    panel->c.who = "Control Panel";
    if (!make_window(panel))
    {
        return; /* refused or out of memory; what was made goes with the program */
    }
    SxCallsEvent ev;
    bool done = false;
    while (!done && sx_calls_wait(&panel->c, &ev))
    {
        if (ev.kind == SX_WIN_EV_CLOSE)
        {
            done = ev.window == panel->window;
        }
        else if (ev.kind == SX_WIN_EV_CLICK)
        {
            for (size_t i = 0; i < SX_CONTROL_PANEL_AREAS; i++)
            {
                if (ev.element == panel->button[i])
                {
                    char note[256];
                    (void)sx_control_panel_press(panel->host, i, note, sizeof note);
                    sx_calls_set_text(&panel->c, panel->note, note);
                }
            }
        }
    }
    sx_calls_close(&panel->c, panel->window);
}

const SxNativeProgram *sx_control_panel_program(void)
{
    static const SxNativeProgram ROW = {.name = "Control Panel",
                                        .what = "native program, MON 175B",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 1,
                                        .system = false,
                                        .create = panel_create,
                                        .run = panel_run,
                                        .destroy = panel_destroy};
    return &ROW;
}
