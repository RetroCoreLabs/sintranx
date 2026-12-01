/*
 * wm.c - the sintranx desktop's window manager (see wm.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "wm.h"

#include <stdio.h>
#include <string.h>

#define PLACE_START 20 /* first window's top left corner */
#define PLACE_STEP  30 /* each next window this much right and down */
#define CLOSE_SIZE  14 /* close box, pixels square */
#define KEEP_VISIBLE 40 /* pixels of title bar that stay on the desktop when dragging */

static bool rect_has(SxRect r, int x, int y)
{
    return (x >= r.x) && (x < r.x + r.w) && (y >= r.y) && (y < r.y + r.h);
}

void sx_wm_init(SxWm *wm, int desk_w, int desk_h)
{
    if (wm == NULL)
    {
        return;
    }
    memset(wm, 0, sizeof *wm);
    wm->desk_w = desk_w;
    wm->desk_h = desk_h;
    wm->next_id = 1;
    wm->drag_id = -1;
}

void sx_wm_resize_desktop(SxWm *wm, int w, int h)
{
    if (wm == NULL)
    {
        return;
    }
    wm->desk_w = w;
    wm->desk_h = h;
}

/* Index of window id in the z-order array, or -1. */
static int index_of(const SxWm *wm, int id)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        if (wm->windows[i].id == id)
        {
            return (int)i;
        }
    }
    return -1;
}

int sx_wm_open(SxWm *wm, const char *title, SxContentKind kind, void *content, int content_w,
               int content_h)
{
    if (wm == NULL || title == NULL || content_w <= 0 || content_h <= 0 ||
        wm->count >= SX_WM_MAX_WINDOWS)
    {
        return -1;
    }
    SxWindow *win = &wm->windows[wm->count];
    memset(win, 0, sizeof *win);
    win->id = wm->next_id;
    wm->next_id++;
    (void)snprintf(win->title, sizeof win->title, "%s", title); /* cut when longer */
    win->kind = kind;
    win->content = content;
    win->frame.w = content_w + (2 * SX_WM_BORDER);
    win->frame.h = content_h + SX_WM_TITLE_H + (2 * SX_WM_BORDER);

    /* Cascade from the window opened just before, the one now in front. */
    int x = PLACE_START;
    int y = PLACE_START;
    if (wm->count > 0)
    {
        x = wm->windows[wm->count - 1].frame.x + PLACE_STEP;
        y = wm->windows[wm->count - 1].frame.y + PLACE_STEP;
    }
    if ((x + win->frame.w > wm->desk_w) || (y + win->frame.h > wm->desk_h - SX_WM_TASKBAR_H))
    {
        x = PLACE_START;
        y = PLACE_START;
    }
    win->frame.x = x;
    win->frame.y = y;
    wm->count++;
    return win->id;
}

int sx_wm_close(SxWm *wm, int id)
{
    if (wm == NULL)
    {
        return -1;
    }
    int i = index_of(wm, id);
    if (i < 0)
    {
        return -1;
    }
    memmove(&wm->windows[i], &wm->windows[i + 1],
            (wm->count - (size_t)i - 1) * sizeof wm->windows[0]);
    wm->count--;
    if (wm->drag_id == id)
    {
        wm->drag_id = -1;
    }
    return 0;
}

int sx_wm_raise(SxWm *wm, int id)
{
    if (wm == NULL)
    {
        return -1;
    }
    int i = index_of(wm, id);
    if (i < 0)
    {
        return -1;
    }
    SxWindow keep = wm->windows[i];
    memmove(&wm->windows[i], &wm->windows[i + 1],
            (wm->count - (size_t)i - 1) * sizeof wm->windows[0]);
    wm->windows[wm->count - 1] = keep;
    return 0;
}

SxWindow *sx_wm_focused(SxWm *wm)
{
    if (wm == NULL || wm->count == 0)
    {
        return NULL;
    }
    return &wm->windows[wm->count - 1];
}

SxWindow *sx_wm_find(SxWm *wm, int id)
{
    if (wm == NULL)
    {
        return NULL;
    }
    int i = index_of(wm, id);
    return (i < 0) ? NULL : &wm->windows[i];
}

SxRect sx_wm_content_rect(const SxWindow *win)
{
    SxRect r = {0, 0, 0, 0};
    if (win == NULL)
    {
        return r;
    }
    r.x = win->frame.x + SX_WM_BORDER;
    r.y = win->frame.y + SX_WM_BORDER + SX_WM_TITLE_H;
    r.w = win->frame.w - (2 * SX_WM_BORDER);
    r.h = win->frame.h - SX_WM_TITLE_H - (2 * SX_WM_BORDER);
    return r;
}

SxRect sx_wm_close_rect(const SxWindow *win)
{
    SxRect r = {0, 0, 0, 0};
    if (win == NULL)
    {
        return r;
    }
    r.w = CLOSE_SIZE;
    r.h = CLOSE_SIZE;
    r.x = win->frame.x + win->frame.w - SX_WM_BORDER - CLOSE_SIZE - 3;
    r.y = win->frame.y + SX_WM_BORDER + ((SX_WM_TITLE_H - CLOSE_SIZE) / 2);
    return r;
}

SxRect sx_wm_taskbar_rect(const SxWm *wm)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL)
    {
        return r;
    }
    r.x = 0;
    r.y = wm->desk_h - SX_WM_TASKBAR_H;
    r.w = wm->desk_w;
    r.h = SX_WM_TASKBAR_H;
    return r;
}

SxRect sx_wm_new_button_rect(const SxWm *wm)
{
    SxRect bar = sx_wm_taskbar_rect(wm);
    SxRect r = {bar.x + 4, bar.y + 4, SX_WM_NEW_BTN_W, bar.h - 8};
    return r;
}

SxWindow *sx_wm_task_window(SxWm *wm, size_t n)
{
    if (wm == NULL)
    {
        return NULL;
    }
    /* Opened order = rising id. Find the n-th smallest id without sorting. */
    int last = 0;
    for (size_t k = 0; k <= n; k++)
    {
        int best = -1;
        for (size_t i = 0; i < wm->count; i++)
        {
            int id = wm->windows[i].id;
            if (id > last && (best < 0 || id < wm->windows[best].id))
            {
                best = (int)i;
            }
        }
        if (best < 0)
        {
            return NULL;
        }
        if (k == n)
        {
            return &wm->windows[best];
        }
        last = wm->windows[best].id;
    }
    return NULL;
}

SxRect sx_wm_task_button_rect(const SxWm *wm, size_t n)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL || n >= wm->count)
    {
        return r;
    }
    SxRect bar = sx_wm_taskbar_rect(wm);
    r.x = bar.x + 4 + SX_WM_NEW_BTN_W + 8 + ((int)n * (SX_WM_TASK_BTN_W + 4));
    r.y = bar.y + 4;
    r.w = SX_WM_TASK_BTN_W;
    r.h = bar.h - 8;
    return r;
}

SxHit sx_wm_hit(const SxWm *wm, int x, int y)
{
    SxHit hit = {SX_HIT_DESKTOP, -1};
    if (wm == NULL)
    {
        return hit;
    }
    SxRect bar = sx_wm_taskbar_rect(wm);
    if (rect_has(bar, x, y))
    {
        hit.kind = SX_HIT_TASKBAR;
        if (rect_has(sx_wm_new_button_rect(wm), x, y))
        {
            hit.kind = SX_HIT_NEW_TERMINAL;
            return hit;
        }
        for (size_t n = 0; n < wm->count; n++)
        {
            if (rect_has(sx_wm_task_button_rect(wm, n), x, y))
            {
                SxWindow *w = sx_wm_task_window((SxWm *)wm, n);
                hit.kind = SX_HIT_TASK_BUTTON;
                hit.window_id = (w != NULL) ? w->id : -1;
                return hit;
            }
        }
        return hit;
    }
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        if (!rect_has(win->frame, x, y))
        {
            continue;
        }
        hit.window_id = win->id;
        if (rect_has(sx_wm_close_rect(win), x, y))
        {
            hit.kind = SX_HIT_CLOSE;
        }
        else if (y < win->frame.y + SX_WM_BORDER + SX_WM_TITLE_H)
        {
            hit.kind = SX_HIT_TITLE;
        }
        else
        {
            hit.kind = SX_HIT_CONTENT;
        }
        return hit;
    }
    return hit;
}

SxHit sx_wm_mouse_down(SxWm *wm, int x, int y)
{
    SxHit hit = sx_wm_hit(wm, x, y);
    if (wm == NULL)
    {
        return hit;
    }
    if (hit.kind == SX_HIT_TITLE || hit.kind == SX_HIT_CONTENT || hit.kind == SX_HIT_CLOSE)
    {
        (void)sx_wm_raise(wm, hit.window_id);
    }
    if (hit.kind == SX_HIT_TITLE)
    {
        const SxWindow *win = sx_wm_focused(wm);
        wm->drag_id = hit.window_id;
        wm->drag_dx = x - win->frame.x;
        wm->drag_dy = y - win->frame.y;
    }
    return hit;
}

bool sx_wm_mouse_move(SxWm *wm, int x, int y)
{
    if (wm == NULL || wm->drag_id < 0)
    {
        return false;
    }
    SxWindow *win = sx_wm_find(wm, wm->drag_id);
    if (win == NULL)
    {
        wm->drag_id = -1;
        return false;
    }
    int nx = x - wm->drag_dx;
    int ny = y - wm->drag_dy;
    /* Keep part of the title bar on the desktop and above the taskbar. */
    const int max_y = wm->desk_h - SX_WM_TASKBAR_H - SX_WM_TITLE_H;
    if (ny < 0)
    {
        ny = 0;
    }
    if (ny > max_y)
    {
        ny = max_y;
    }
    if (nx > wm->desk_w - KEEP_VISIBLE)
    {
        nx = wm->desk_w - KEEP_VISIBLE;
    }
    if (nx + win->frame.w < KEEP_VISIBLE)
    {
        nx = KEEP_VISIBLE - win->frame.w;
    }
    win->frame.x = nx;
    win->frame.y = ny;
    return true;
}

void sx_wm_mouse_up(SxWm *wm)
{
    if (wm != NULL)
    {
        wm->drag_id = -1;
    }
}
