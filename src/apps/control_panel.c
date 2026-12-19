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

#include "control_icons.h"
#include "wincalls.h"

/* The areas of PLAN J1. Directories & images (the Disc drives window), Users, Services, Terminals, Network, Desktop, Time & date and Keyboard are today's tools, opened through their
 * start menu rows; the others have no window yet. */
static const SxControlPanelArea AREAS[SX_CONTROL_PANEL_AREAS] = {
    {"Directories & images", "Disc drives"}, {"Network", "Network"},  {"Users", "Users"},
    {"Services", "Services"},       {"Terminals", "Terminals"}, {"Printers", NULL},
    {"Desktop", "Desktop settings"},              {"Time & date", "Time & date"}, {"Keyboard", "Keyboard"},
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
    COLUMNS = 3,
    ICON_TOP = 24, /* the icon under the button's label row */
    BUTTON_H = ICON_TOP + SX_ICON_SIZE + 6,
    NOTE_Y = SX_CALLS_MARGIN + (4 * BUTTON_H) + (4 * SX_CALLS_GAP),
};
// clang-format on

typedef struct
{
    SxCalls c;
    const SxControlPanelHost *host;
    uint32_t window;
    uint32_t button[SX_CONTROL_PANEL_AREAS];
    uint32_t icon[SX_CONTROL_PANEL_AREAS]; /* a picture element on its button; 0 none */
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
    /* Every button as wide as the longest label needs, so none is cut. */
    int button_w = 0;
    for (size_t i = 0; i < SX_CONTROL_PANEL_AREAS; i++)
    {
        button_w = SDL_max(button_w, sx_calls_button_w(AREAS[i].label));
    }
    const int win_w = (2 * SX_CALLS_MARGIN) + (COLUMNS * button_w) + ((COLUMNS - 1) * SX_CALLS_GAP);
    const int win_h = NOTE_Y + rh + SX_CALLS_MARGIN;
    panel->window = sx_calls_open(&panel->c, win_w, win_h, SX_WIN_FLAG_MINIMISE, "Control Panel");
    if (panel->window == 0)
    {
        return false;
    }
    for (size_t i = 0; i < SX_CONTROL_PANEL_AREAS; i++)
    {
        const int col = (int)(i % COLUMNS);
        const int row = (int)(i / COLUMNS);
        const SxRect r = {SX_CALLS_MARGIN + (col * (button_w + SX_CALLS_GAP)),
                          SX_CALLS_MARGIN + (row * (BUTTON_H + SX_CALLS_GAP)), button_w, BUTTON_H};
        panel->button[i] = sx_calls_create(&panel->c, SX_WIN_BUTTON, panel->window, r,
                                           AREAS[i].label);
        /* The area's icon: a picture element (window call kind 11) over the button, under its
         * label, in the middle. A click there is the button's: clicks go to the button under
         * the point (wincall.c sx_win_click, element_at with buttons only). */
        uint8_t pixels[SX_ICON_BYTES];
        if (sx_control_icon(i, pixels) == 0)
        {
            const SxRect at = {r.x + ((r.w - SX_ICON_SIZE) / 2), r.y + ICON_TOP, SX_ICON_SIZE,
                               SX_ICON_SIZE};
            panel->icon[i] = sx_calls_create(&panel->c, SX_WIN_PICTURE, panel->window, at, "");
            if (panel->icon[i] != 0 &&
                sx_calls_picture(&panel->c, panel->icon[i], pixels, sizeof pixels) != SX_WIN_OK)
            {
                SDL_Log("Control Panel: the icon of %s was refused", AREAS[i].label);
            }
        }
    }
    panel->note = sx_calls_create(&panel->c, SX_WIN_LABEL, panel->window,
                                  (SxRect){SX_CALLS_MARGIN, NOTE_Y, win_w - (2 * SX_CALLS_MARGIN),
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
