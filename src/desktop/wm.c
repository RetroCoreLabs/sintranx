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

#include <string.h>

#define PLACE_START  20 /* first window's top left corner */
#define PLACE_STEP   30 /* each next window this much right and down */
#define KEEP_VISIBLE 40 /* pixels of title bar that stay on the desktop when dragging */
#define BOX_GAP      3  /* between the title bar boxes */

static bool rect_has(SxRect r, int x, int y)
{
    return (x >= r.x) && (x < r.x + r.w) && (y >= r.y) && (y < r.y + r.h);
}

/* Pixels for size * scale, rounded to the nearest. */
static int scaled(int size, float scale)
{
    return (int)(((float)size * scale) + 0.5f);
}

/* The size that scaled() makes into pixels, rounded to the nearest. */
/* The title bar and, below it, the window's menu bar (sx_wm_set_bar): the part of the frame
 * above the contents that does not scale. */
static int head_h(const SxWindow *win)
{
    return SX_WM_TITLE_H + win->bar_h;
}

static int unscaled(int pixels, float scale)
{
    return (int)(((float)pixels / scale) + 0.5f);
}

static int limited(int value, int low, int high)
{
    if (value < low)
    {
        return low;
    }
    return (value > high) ? high : value;
}

/* Has a taskbar button: of the session shown, not hidden by its program. */
static bool has_button(const SxWm *wm, const SxWindow *win)
{
    return (win->session == wm->session) && !win->hidden;
}

bool sx_wm_is_shown(const SxWm *wm, const SxWindow *win)
{
    return (wm != NULL) && (win != NULL) && has_button(wm, win) && !win->minimized;
}

/* Set the title: UTF-8, cut to SX_WM_TITLE_MAX bytes, never inside a character. */
static void copy_title(SxWindow *win, const char *title)
{
    size_t len = strlen(title);
    if (len > SX_WM_TITLE_MAX)
    {
        len = SX_WM_TITLE_MAX;
        /* 10xxxxxx continues a character: go back to the byte that starts it. */
        while (len > 0 && ((unsigned char)title[len] & 0xC0u) == 0x80u)
        {
            len--;
        }
    }
    memcpy(win->title, title, len);
    win->title[len] = '\0';
}

/* The frame size that holds contents of base size at scale. */
static void frame_size_for(SxWindow *win, float scale)
{
    win->frame.w = scaled(win->base_w, scale) + (2 * SX_WM_BORDER);
    win->frame.h = scaled(win->base_h, scale) + head_h(win) + (2 * SX_WM_BORDER);
}

/* The desktop above the taskbar. */
static SxRect work_area(const SxWm *wm)
{
    SxRect r = {0, 0, wm->desk_w, wm->desk_h - SX_WM_TASKBAR_H};
    if (r.h < 0)
    {
        r.h = 0;
    }
    return r;
}

/* Put the frame at (x, y), moved as needed to keep part of the title bar on the desktop and
 * above the taskbar. */
static void place_frame(const SxWm *wm, SxWindow *win, int x, int y)
{
    const int max_y = wm->desk_h - SX_WM_TASKBAR_H - SX_WM_TITLE_H;
    if (y > max_y)
    {
        y = max_y;
    }
    if (y < 0)
    {
        y = 0;
    }
    if (x > wm->desk_w - KEEP_VISIBLE)
    {
        x = wm->desk_w - KEEP_VISIBLE;
    }
    if (x + win->frame.w < KEEP_VISIBLE)
    {
        x = KEEP_VISIBLE - win->frame.w;
    }
    win->frame.x = x;
    win->frame.y = y;
}

/* Fill the work area with the window: the largest scale whose contents fit, or for a resizable
 * window the largest contents that fit at its own scale. */
static void fit_maximized(const SxWm *wm, SxWindow *win)
{
    SxRect area = work_area(wm);
    win->frame = area;
    if (win->resizable)
    {
        const int inner_w = area.w - (2 * SX_WM_BORDER);
        const int inner_h = area.h - head_h(win) - (2 * SX_WM_BORDER);
        win->scale = win->restore_scale;
        /* Rounded down so the contents fit; at least 1 on a desktop with no room. */
        win->base_w = limited((int)((float)inner_w / win->scale), 1, win->max_w);
        win->base_h = limited((int)((float)inner_h / win->scale), 1, win->max_h);
        return;
    }
    const float avail_w = (float)(area.w - (2 * SX_WM_BORDER));
    const float avail_h = (float)(area.h - head_h(win) - (2 * SX_WM_BORDER));
    float sw = avail_w / (float)win->base_w;
    float sh = avail_h / (float)win->base_h;
    float s = (sw < sh) ? sw : sh;
    win->scale = (s > 0.0f) ? s : win->default_scale;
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
    for (size_t i = 0; i < wm->count; i++)
    {
        if (wm->windows[i].maximized)
        {
            fit_maximized(wm, &wm->windows[i]);
        }
    }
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

int sx_wm_open(SxWm *wm, const char *title, SxContentKind kind, void *content, int base_w,
               int base_h, float scale, uint32_t session)
{
    if (wm == NULL || title == NULL || base_w <= 0 || base_h <= 0 || !(scale > 0.0f) ||
        wm->count >= SX_WM_MAX_WINDOWS)
    {
        return -1;
    }
    SxWindow *win = &wm->windows[wm->count];
    memset(win, 0, sizeof *win);
    win->id = wm->next_id;
    wm->next_id++;
    copy_title(win, title); /* cut when longer */
    win->kind = kind;
    win->content = content;
    win->session = session;
    win->base_w = base_w;
    win->base_h = base_h;
    win->open_w = base_w;
    win->open_h = base_h;
    win->scale = scale;
    win->default_scale = scale;
    frame_size_for(win, scale);

    /* Cascade from the window now in front, when it is on the desktop. */
    int x = PLACE_START;
    int y = PLACE_START;
    const SxWindow *front = sx_wm_focused(wm);
    if (front != NULL && !front->maximized)
    {
        x = front->frame.x + PLACE_STEP;
        y = front->frame.y + PLACE_STEP;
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

void sx_wm_show_session(SxWm *wm, uint32_t session)
{
    if (wm != NULL)
    {
        wm->session = session;
        wm->drag_id = -1;
        wm->menu_open = false;
    }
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
    if (wm->popup_open && wm->popup_window == id)
    {
        wm->popup_open = false;
    }
    return 0;
}

/* Raise one window; its question boxes stay in front of it. */
static int raise_one(SxWm *wm, int id);

int sx_wm_raise(SxWm *wm, int id)
{
    if (raise_one(wm, id) != 0)
    {
        return -1;
    }
    int boxes[SX_WM_MAX_WINDOWS];
    size_t n = 0;
    for (size_t i = 0; i < wm->count; i++)
    {
        if (wm->windows[i].box_of == id)
        {
            boxes[n++] = wm->windows[i].id;
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        (void)raise_one(wm, boxes[i]); /* there: it was found above */
    }
    return 0;
}

static int raise_one(SxWm *wm, int id)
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
    keep.minimized = false;
    memmove(&wm->windows[i], &wm->windows[i + 1],
            (wm->count - (size_t)i - 1) * sizeof wm->windows[0]);
    wm->windows[wm->count - 1] = keep;
    return 0;
}

int sx_wm_minimize(SxWm *wm, int id)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->minimized = true;
    if (wm->drag_id == id)
    {
        wm->drag_id = -1;
    }
    return 0;
}

int sx_wm_set_boxes(SxWm *wm, int id, bool minimize, bool maximize, bool close)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->no_minimize = !minimize;
    win->no_maximize = !maximize;
    win->no_close = !close;
    return 0;
}

int sx_wm_toggle_maximize(SxWm *wm, int id)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    if (win->maximized)
    {
        win->maximized = false;
        win->frame = win->restore_frame;
        win->scale = win->restore_scale;
        win->base_w = win->restore_base_w;
        win->base_h = win->restore_base_h;
        return 0;
    }
    win->restore_frame = win->frame;
    win->restore_scale = win->scale;
    win->restore_base_w = win->base_w;
    win->restore_base_h = win->base_h;
    win->maximized = true;
    fit_maximized(wm, win);
    return 0;
}

int sx_wm_default_size(SxWm *wm, int id)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    if (win->maximized)
    {
        win->maximized = false;
        win->frame.x = win->restore_frame.x;
        win->frame.y = win->restore_frame.y;
    }
    win->scale = win->default_scale;
    if (win->resizable)
    {
        win->base_w = win->open_w;
        win->base_h = win->open_h;
    }
    frame_size_for(win, win->scale);
    /* Keep the corner, but not below the work area's bottom or off its left/top. */
    const int max_y = wm->desk_h - SX_WM_TASKBAR_H - win->frame.h;
    if (win->frame.y > max_y)
    {
        win->frame.y = max_y;
    }
    if (win->frame.y < 0)
    {
        win->frame.y = 0;
    }
    if (win->frame.x < 0)
    {
        win->frame.x = 0;
    }
    return 0;
}

int sx_wm_set_resizable(SxWm *wm, int id, int min_w, int min_h, int max_w, int max_h)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL || min_w <= 0 || min_h <= 0 || max_w < min_w || max_h < min_h)
    {
        return -1;
    }
    win->resizable = true;
    win->min_w = min_w;
    win->min_h = min_h;
    win->max_w = max_w;
    win->max_h = max_h;
    if (win->maximized)
    {
        fit_maximized(wm, win);
    }
    return 0;
}

/* Move a window's question boxes by as much as the window moved. */
static void move_boxes(SxWm *wm, const SxWindow *win, int dx, int dy)
{
    for (size_t i = 0; i < wm->count && (dx != 0 || dy != 0); i++)
    {
        SxWindow *box = &wm->windows[i];
        if (box->box_of == win->id && box != win)
        {
            place_frame(wm, box, box->frame.x + dx, box->frame.y + dy);
        }
    }
}

/* Move a window, and its boxes with it. */
static void move_window(SxWm *wm, SxWindow *win, int x, int y)
{
    const int old_x = win->frame.x;
    const int old_y = win->frame.y;
    place_frame(wm, win, x, y);
    move_boxes(wm, win, win->frame.x - old_x, win->frame.y - old_y);
}

int sx_wm_set_box(SxWm *wm, int id, int box_of, bool system)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    const SxWindow *owner = (box_of != id) ? sx_wm_find(wm, box_of) : NULL;
    SxRect over = work_area(wm);
    if (!system && owner != NULL)
    {
        over = owner->frame;
    }
    win->box_of = (owner != NULL && !system) ? box_of : 0;
    win->system_box = system;
    win->question = !system;
    place_frame(wm, win, over.x + ((over.w - win->frame.w) / 2),
                over.y + ((over.h - win->frame.h) / 2));
    return 0;
}

int sx_wm_set_system_band(SxWm *wm, int id, bool band)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->system_band = band;
    return 0;
}

int sx_wm_set_bar(SxWm *wm, int id, int bar_h)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL || bar_h < 0)
    {
        return -1;
    }
    win->bar_h = bar_h;
    if (win->maximized)
    {
        fit_maximized(wm, win);
    }
    else
    {
        frame_size_for(win, win->scale);
    }
    return 0;
}

SxRect sx_wm_bar_rect(const SxWindow *win)
{
    SxRect r = {0, 0, 0, 0};
    if (win != NULL && win->bar_h > 0)
    {
        r.x = win->frame.x + SX_WM_BORDER;
        r.y = win->frame.y + SX_WM_BORDER + SX_WM_TITLE_H;
        r.w = win->frame.w - (2 * SX_WM_BORDER);
        r.h = win->bar_h;
    }
    return r;
}

bool sx_wm_has_system_band(const SxWindow *win)
{
    return win != NULL && (win->system_box || win->system_band);
}

void sx_wm_set_locked(SxWm *wm, bool locked)
{
    if (wm == NULL)
    {
        return;
    }
    wm->locked = locked;
    wm->menu_open = false;
    for (size_t i = 0; i < wm->count && !locked; i++)
    {
        wm->windows[i].unlocked = false;
    }
}

int sx_wm_set_unlocked(SxWm *wm, int id, bool unlocked)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->unlocked = unlocked;
    return 0;
}

bool sx_wm_reacts(const SxWm *wm, const SxWindow *win)
{
    return wm != NULL && win != NULL && (!wm->locked || win->unlocked);
}

int sx_wm_move_resize(SxWm *wm, int id, int x, int y, int w, int h)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL || win->maximized || w <= 0 || h <= 0)
    {
        return -1;
    }
    win->base_w = win->resizable ? limited(w, win->min_w, win->max_w) : w;
    win->base_h = win->resizable ? limited(h, win->min_h, win->max_h) : h;
    frame_size_for(win, win->scale);
    move_window(wm, win, x, y);
    return 0;
}

int sx_wm_place(SxWm *wm, int id, int x, int y, int w, int h)
{
    SxWindow *win = sx_wm_find(wm, id);
    const int inner_w = w - (2 * SX_WM_BORDER);
    const int inner_h = h - ((win != NULL) ? head_h(win) : SX_WM_TITLE_H) - (2 * SX_WM_BORDER);
    if (win == NULL || win->maximized || inner_w <= 0 || inner_h <= 0)
    {
        return -1;
    }
    if (win->resizable)
    {
        /* As a drag of the border does (sx_wm_mouse_move): the scale stays. */
        win->base_w = limited(unscaled(inner_w, win->scale), win->min_w, win->max_w);
        win->base_h = limited(unscaled(inner_h, win->scale), win->min_h, win->max_h);
    }
    else
    {
        /* As maximise does for such a window (fit_maximized): the side that fits first decides. */
        const float sw = (float)inner_w / (float)win->base_w;
        const float sh = (float)inner_h / (float)win->base_h;
        win->scale = (sw < sh) ? sw : sh;
    }
    frame_size_for(win, win->scale);
    move_window(wm, win, x, y);
    return 0;
}

int sx_wm_set_scalable(SxWm *wm, int id, bool on)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->scalable = on;
    return 0;
}

int sx_wm_set_hidden(SxWm *wm, int id, bool hidden)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    if (win->hidden == hidden)
    {
        return 0;
    }
    win->hidden = hidden;
    if (!hidden)
    {
        return sx_wm_raise(wm, id);
    }
    if (wm->drag_id == id)
    {
        wm->drag_id = -1;
    }
    return 0;
}

int sx_wm_set_no_focus(SxWm *wm, int id, bool no_focus)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->no_focus = no_focus;
    return 0;
}

int sx_wm_set_keyboard_box(SxWm *wm, int id, bool on)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->keyboard_box = on;
    return 0;
}

int sx_wm_set_menu_box(SxWm *wm, int id, bool on)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return -1;
    }
    win->menu_box = on;
    return 0;
}

int sx_wm_popup_open(SxWm *wm, int id, const char *const *items, const bool *checked,
                     const bool *greyed, size_t count)
{
    if (sx_wm_find(wm, id) == NULL || items == NULL)
    {
        return -1;
    }
    wm->popup_count = (count < SX_WM_POPUP_MAX) ? count : SX_WM_POPUP_MAX;
    for (size_t i = 0; i < wm->popup_count; i++)
    {
        wm->popup_items[i] = items[i];
        wm->popup_checked[i] = (checked != NULL) && checked[i];
        wm->popup_greyed[i] = (greyed != NULL) && greyed[i];
    }
    wm->popup_window = id;
    wm->popup_open = true;
    wm->menu_open = false;
    return 0;
}

void sx_wm_popup_close(SxWm *wm)
{
    if (wm != NULL)
    {
        wm->popup_open = false;
    }
}

SxRect sx_wm_popup_rect(const SxWm *wm)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL || !wm->popup_open)
    {
        return r;
    }
    const SxWindow *win = NULL;
    for (size_t i = 0; i < wm->count; i++)
    {
        win = (wm->windows[i].id == wm->popup_window) ? &wm->windows[i] : win;
    }
    if (win == NULL)
    {
        return r;
    }
    const SxRect box = sx_wm_box_rect(win, SX_HIT_WINDOW_MENU);
    r.x = (box.w > 0) ? box.x : win->frame.x;
    r.y = (box.w > 0) ? (box.y + box.h + 2) : (win->frame.y + SX_WM_TITLE_H);
    r.w = SX_WM_POPUP_W;
    r.h = (int)wm->popup_count * SX_WM_MENU_ITEM_H;
    if (r.x + r.w > wm->desk_w)
    {
        r.x = wm->desk_w - r.w; /* stays on the desktop */
    }
    r.x = (r.x < 0) ? 0 : r.x;
    return r;
}

SxRect sx_wm_popup_item_rect(const SxWm *wm, size_t item)
{
    SxRect r = sx_wm_popup_rect(wm);
    if (r.w == 0 || item >= wm->popup_count)
    {
        SxRect none = {0, 0, 0, 0};
        return none;
    }
    r.y += (int)item * SX_WM_MENU_ITEM_H;
    r.h = SX_WM_MENU_ITEM_H;
    return r;
}

int sx_wm_set_title(SxWm *wm, int id, const char *title)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL || title == NULL)
    {
        return -1;
    }
    copy_title(win, title);
    return 0;
}

SxWindow *sx_wm_focused(SxWm *wm)
{
    if (wm == NULL)
    {
        return NULL;
    }
    for (size_t i = wm->count; i > 0; i--)
    {
        if (sx_wm_is_shown(wm, &wm->windows[i - 1]) && !wm->windows[i - 1].no_focus)
        {
            return &wm->windows[i - 1];
        }
    }
    return NULL;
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
    const int inner_x = win->frame.x + SX_WM_BORDER;
    const int inner_y = win->frame.y + SX_WM_BORDER + head_h(win);
    const int inner_w = win->frame.w - (2 * SX_WM_BORDER);
    const int inner_h = win->frame.h - head_h(win) - (2 * SX_WM_BORDER);
    r.w = scaled(win->base_w, win->scale);
    r.h = scaled(win->base_h, win->scale);
    r.x = inner_x + ((inner_w - r.w) / 2);
    r.y = inner_y + ((inner_h - r.h) / 2);
    return r;
}

SxRect sx_wm_box_rect(const SxWindow *win, SxHitKind kind)
{
    SxRect r = {0, 0, 0, 0};
    bool off = false;
    int slot = 0; /* from the right: close 0, maximise 1, minimise 2, keyboard 3, menu 4 */
    if (win == NULL)
    {
        return r;
    }
    switch (kind)
    {
    case SX_HIT_CLOSE:
        slot = 0;
        off = win->no_close;
        break;
    case SX_HIT_MAXIMIZE:
        slot = 1;
        off = win->no_maximize;
        break;
    case SX_HIT_MINIMIZE:
        slot = 2;
        off = win->no_minimize;
        break;
    case SX_HIT_KEYBOARD:
        slot = 3;
        off = !win->keyboard_box;
        break;
    case SX_HIT_WINDOW_MENU:
        slot = win->keyboard_box ? 4 : 3;
        off = !win->menu_box;
        break;
    default:
        return r;
    }
    if (off)
    {
        return r;
    }
    r.w = SX_WM_BOX;
    r.h = SX_WM_BOX;
    r.x = win->frame.x + win->frame.w - SX_WM_BORDER - BOX_GAP -
          ((slot + 1) * SX_WM_BOX) - (slot * BOX_GAP);
    r.y = win->frame.y + SX_WM_BORDER + ((SX_WM_TITLE_H - SX_WM_BOX) / 2);
    return r;
}

SxRect sx_wm_taskbar_rect(const SxWm *wm)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL)
    {
        return r;
    }
    r.y = wm->desk_h - SX_WM_TASKBAR_H;
    r.w = wm->desk_w;
    r.h = SX_WM_TASKBAR_H;
    return r;
}

void sx_wm_set_menu(SxWm *wm, const char *const *items, size_t count, const bool *line_above)
{
    if (wm == NULL || (items == NULL && count > 0))
    {
        return;
    }
    wm->menu_count = (count < SX_WM_MENU_MAX) ? count : SX_WM_MENU_MAX;
    for (size_t i = 0; i < wm->menu_count; i++)
    {
        wm->menu_items[i] = items[i];
        wm->menu_line[i] = (line_above != NULL) && line_above[i];
    }
}

SxRect sx_wm_menu_item_rect(const SxWm *wm, size_t item)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL || item >= wm->menu_count)
    {
        return r;
    }
    r = sx_wm_menu_rect(wm);
    for (size_t i = 0; i <= item; i++)
    {
        r.y += wm->menu_line[i] ? SX_WM_MENU_LINE_H : 0;
    }
    r.y += (int)item * SX_WM_MENU_ITEM_H;
    r.h = SX_WM_MENU_ITEM_H;
    return r;
}

SxRect sx_wm_menu_rect(const SxWm *wm)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL)
    {
        return r;
    }
    SxRect bar = sx_wm_taskbar_rect(wm);
    r.w = SX_WM_MENU_W;
    for (size_t i = 0; i < wm->menu_count; i++)
    {
        r.h += SX_WM_MENU_ITEM_H + (wm->menu_line[i] ? SX_WM_MENU_LINE_H : 0);
    }
    r.x = bar.x + 4;
    r.y = bar.y - r.h;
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
            if (has_button(wm, &wm->windows[i]) && id > last && (best < 0 || id < wm->windows[best].id))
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

/* How many taskbar buttons there are: the windows that are not hidden. */
static size_t task_count(const SxWm *wm)
{
    size_t count = 0;
    for (size_t i = 0; i < wm->count; i++)
    {
        if (has_button(wm, &wm->windows[i]))
        {
            count++;
        }
    }
    return count;
}

SxRect sx_wm_task_button_rect(const SxWm *wm, size_t n)
{
    SxRect r = {0, 0, 0, 0};
    if (wm == NULL || n >= task_count(wm))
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

static SxHit hit_taskbar(const SxWm *wm, int x, int y)
{
    SxHit hit = {SX_HIT_TASKBAR, -1, -1};
    if (rect_has(sx_wm_new_button_rect(wm), x, y))
    {
        hit.kind = SX_HIT_START;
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

/* Which edges of a resizable window the point, inside the frame and below the title bar, takes
 * hold of. Returns true when any. */
static bool grip_at(const SxWindow *win, int x, int y, bool *right, bool *bottom)
{
    const bool can = (win->resizable || win->scalable) && !win->maximized;
    *right = can && (x >= win->frame.x + win->frame.w - SX_WM_GRIP);
    *bottom = can && (y >= win->frame.y + win->frame.h - SX_WM_GRIP);
    return *right || *bottom;
}

SxHit sx_wm_hit(const SxWm *wm, int x, int y)
{
    SxHit hit = {SX_HIT_DESKTOP, -1, -1};
    if (wm == NULL)
    {
        return hit;
    }
    if (wm->locked && rect_has(sx_wm_taskbar_rect(wm), x, y))
    {
        return hit; /* locked: the taskbar does not react */
    }
    const SxRect popup = sx_wm_popup_rect(wm);
    if (wm->popup_open && rect_has(popup, x, y))
    {
        hit.kind = SX_HIT_POPUP_ITEM;
        hit.window_id = wm->popup_window;
        for (size_t i = 0; i < wm->popup_count; i++)
        {
            if (rect_has(sx_wm_popup_item_rect(wm, i), x, y) && !wm->popup_greyed[i])
            {
                hit.item = (int)i;
            }
        }
        return hit;
    }
    SxRect menu = sx_wm_menu_rect(wm);
    if (wm->menu_open && rect_has(menu, x, y))
    {
        hit.kind = SX_HIT_MENU_ITEM;
        for (size_t i = 0; i < wm->menu_count; i++)
        {
            if (rect_has(sx_wm_menu_item_rect(wm, i), x, y))
            {
                hit.item = (int)i;
            }
        }
        return hit;
    }
    if (rect_has(sx_wm_taskbar_rect(wm), x, y))
    {
        return hit_taskbar(wm, x, y);
    }
    static const SxHitKind BOXES[] = {SX_HIT_CLOSE, SX_HIT_MAXIMIZE, SX_HIT_MINIMIZE,
                                      SX_HIT_KEYBOARD, SX_HIT_WINDOW_MENU};
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        if (!sx_wm_is_shown(wm, win) || !rect_has(win->frame, x, y))
        {
            continue;
        }
        if (!sx_wm_reacts(wm, win))
        {
            return hit; /* locked: the window does not react, nor what is behind it */
        }
        hit.window_id = win->id;
        for (size_t b = 0; b < sizeof BOXES / sizeof BOXES[0]; b++)
        {
            if (rect_has(sx_wm_box_rect(win, BOXES[b]), x, y))
            {
                hit.kind = BOXES[b];
                return hit;
            }
        }
        bool right = false;
        bool bottom = false;
        if (y < win->frame.y + SX_WM_BORDER + SX_WM_TITLE_H)
        {
            hit.kind = SX_HIT_TITLE;
        }
        else if (grip_at(win, x, y, &right, &bottom))
        {
            hit.kind = SX_HIT_RESIZE;
        }
        else
        {
            hit.kind = SX_HIT_CONTENT;
        }
        return hit;
    }
    return hit;
}

SxHit sx_wm_mouse_down(SxWm *wm, int x, int y, int clicks)
{
    SxHit hit = sx_wm_hit(wm, x, y);
    if (wm == NULL)
    {
        return hit;
    }
    /* The Start button opens or closes the menu; every other click closes it. */
    wm->menu_open = (hit.kind == SX_HIT_START) ? !wm->menu_open : false;
    /* A click on a window menu's item chooses it and closes the menu; any other click closes
     * it too, except on the menu box, where the caller opens or closes it. */
    if (hit.kind == SX_HIT_POPUP_ITEM)
    {
        wm->popup_open = (hit.item < 0) && wm->popup_open; /* greyed: stays open */
        return hit;
    }
    if (hit.kind != SX_HIT_WINDOW_MENU)
    {
        wm->popup_open = false;
    }
    if (hit.window_id < 0)
    {
        return hit;
    }
    (void)sx_wm_raise(wm, hit.window_id);
    SxWindow *win = sx_wm_find(wm, hit.window_id);
    switch (hit.kind)
    {
    case SX_HIT_MINIMIZE:
        (void)sx_wm_minimize(wm, hit.window_id);
        break;
    case SX_HIT_MAXIMIZE:
        (void)sx_wm_toggle_maximize(wm, hit.window_id);
        break;
    case SX_HIT_TITLE:
        if (clicks >= 2)
        {
            (void)sx_wm_default_size(wm, hit.window_id);
        }
        else if (!win->maximized)
        {
            wm->drag_id = hit.window_id;
            wm->resize_w = false;
            wm->resize_h = false;
            wm->drag_dx = x - win->frame.x;
            wm->drag_dy = y - win->frame.y;
        }
        break;
    case SX_HIT_RESIZE:
        wm->drag_id = hit.window_id;
        (void)grip_at(win, x, y, &wm->resize_w, &wm->resize_h); /* hit, so there is one */
        wm->drag_dx = win->frame.x + win->frame.w - x;
        wm->drag_dy = win->frame.y + win->frame.h - y;
        break;
    default:
        break; /* contents, close and task buttons: raised above; the rest is the caller's */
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
    if (!wm->resize_w && !wm->resize_h)
    {
        move_window(wm, win, x - wm->drag_dx, y - wm->drag_dy);
        return true;
    }
    if (win->maximized) /* maximised during the drag: the drag is over */
    {
        wm->drag_id = -1;
        return false;
    }
    if (!win->resizable)
    {
        /* A scalable window (sx_wm_set_scalable): the dragged size gives the scale. */
        const float w = (float)(x + wm->drag_dx - win->frame.x - (2 * SX_WM_BORDER));
        const float h =
            (float)(y + wm->drag_dy - win->frame.y - head_h(win) - (2 * SX_WM_BORDER));
        const float sw = w / (float)win->base_w;
        const float sh = h / (float)win->base_h;
        float s = (wm->resize_w && wm->resize_h) ? ((sw < sh) ? sw : sh) : wm->resize_w ? sw : sh;
        s = (s < SX_WM_MIN_SCALE) ? SX_WM_MIN_SCALE : s;
        win->scale = s;
        frame_size_for(win, s);
        return true;
    }
    if (wm->resize_w)
    {
        const int w = x + wm->drag_dx - win->frame.x - (2 * SX_WM_BORDER);
        win->base_w = limited(unscaled(w, win->scale), win->min_w, win->max_w);
    }
    if (wm->resize_h)
    {
        const int h = y + wm->drag_dy - win->frame.y - head_h(win) - (2 * SX_WM_BORDER);
        win->base_h = limited(unscaled(h, win->scale), win->min_h, win->max_h);
    }
    frame_size_for(win, win->scale);
    return true;
}

void sx_wm_mouse_up(SxWm *wm)
{
    if (wm != NULL)
    {
        wm->drag_id = -1;
    }
}
