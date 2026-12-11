/*
 * test_wm.c - the desktop's window manager (src/desktop/wm.c).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <string.h>

#include "test.h"
#include "wm.h"

static SxWm g_wm;

/* A terminal-shaped window: 80 x 25 cells of 8 pixels, default scale 2 (640 x 400). */
static int open_one(const char *title)
{
    static int dummy;
    return sx_wm_open(&g_wm, title, SX_CONTENT_TERMINAL, &dummy, 640, 200, 2.0f, 0);
}

static void test_wm_open_cascades_and_focuses(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("TERM 1");
    int b = open_one("TERM 2");
    CHECK(a > 0 && b > a);
    CHECK(g_wm.count == 2);
    const SxWindow *wa = sx_wm_find(&g_wm, a);
    const SxWindow *wb = sx_wm_find(&g_wm, b);
    CHECK(wa->frame.x == 20 && wa->frame.y == 20);
    CHECK(wb->frame.x == 50 && wb->frame.y == 50);
    CHECK(wa->frame.w == 1280 + (2 * SX_WM_BORDER));
    CHECK(wa->frame.h == 400 + SX_WM_TITLE_H + (2 * SX_WM_BORDER));
    CHECK(sx_wm_focused(&g_wm)->id == b); /* the newest is in front */
}

static void test_wm_open_wraps_at_edge(void)
{
    sx_wm_init(&g_wm, 1320, 600); /* a 1284-wide frame fits at x 20, not at x 50 */
    (void)open_one("A");
    int b = open_one("B");
    CHECK(sx_wm_find(&g_wm, b)->frame.x == 20);
}

static void test_wm_hit_front_window_wins(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    int b = open_one("B");
    /* (100, 100) is inside both; B is in front. */
    SxHit h = sx_wm_hit(&g_wm, 100, 100);
    CHECK(h.kind == SX_HIT_CONTENT && h.window_id == b);
    /* (25, 30) is in A's title bar only. */
    h = sx_wm_hit(&g_wm, 25, 30);
    CHECK(h.kind == SX_HIT_TITLE && h.window_id == a);
    SxRect close = sx_wm_box_rect(sx_wm_find(&g_wm, b), SX_HIT_CLOSE);
    h = sx_wm_hit(&g_wm, close.x + 1, close.y + 1);
    CHECK(h.kind == SX_HIT_CLOSE && h.window_id == b);
    h = sx_wm_hit(&g_wm, 1500, 900);
    CHECK(h.kind == SX_HIT_DESKTOP && h.window_id == -1);
    SxRect mn = sx_wm_box_rect(sx_wm_find(&g_wm, b), SX_HIT_MINIMIZE);
    SxRect mx = sx_wm_box_rect(sx_wm_find(&g_wm, b), SX_HIT_MAXIMIZE);
    CHECK(sx_wm_hit(&g_wm, mn.x + 1, mn.y + 1).kind == SX_HIT_MINIMIZE);
    CHECK(sx_wm_hit(&g_wm, mx.x + 1, mx.y + 1).kind == SX_HIT_MAXIMIZE);
    CHECK(mn.x < mx.x && mx.x < close.x); /* minimise, maximise, close from left to right */
}

static void test_wm_click_raises(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    (void)open_one("B");
    SxHit h = sx_wm_mouse_down(&g_wm, 25, 30, 1); /* A's title bar */
    sx_wm_mouse_up(&g_wm);
    CHECK(h.window_id == a);
    CHECK(sx_wm_focused(&g_wm)->id == a);
}

static void test_wm_drag_moves_and_stays_on_desktop(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    (void)sx_wm_mouse_down(&g_wm, 30, 25, 1); /* 10, 5 inside the frame */
    CHECK(sx_wm_mouse_move(&g_wm, 330, 225));
    const SxWindow *w = sx_wm_find(&g_wm, a);
    CHECK(w->frame.x == 320 && w->frame.y == 220);
    (void)sx_wm_mouse_move(&g_wm, 5000, 5000); /* far off the bottom right */
    CHECK(w->frame.x == 1600 - 40);
    CHECK(w->frame.y == 1000 - SX_WM_TASKBAR_H - SX_WM_TITLE_H);
    (void)sx_wm_mouse_move(&g_wm, -5000, -5000);
    CHECK(w->frame.y == 0);
    CHECK(w->frame.x + w->frame.w == 40);
    sx_wm_mouse_up(&g_wm);
    CHECK(!sx_wm_mouse_move(&g_wm, 100, 100)); /* no drag after the button is up */
}

static void test_wm_taskbar(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    int b = open_one("B");
    SxRect nb = sx_wm_new_button_rect(&g_wm);
    SxHit h = sx_wm_hit(&g_wm, nb.x + 1, nb.y + 1);
    CHECK(h.kind == SX_HIT_START);
    (void)sx_wm_raise(&g_wm, a); /* front-to-back order changes, button order does not */
    SxRect b0 = sx_wm_task_button_rect(&g_wm, 0);
    SxRect b1 = sx_wm_task_button_rect(&g_wm, 1);
    CHECK(sx_wm_hit(&g_wm, b0.x + 1, b0.y + 1).window_id == a);
    CHECK(sx_wm_hit(&g_wm, b1.x + 1, b1.y + 1).window_id == b);
    CHECK(sx_wm_hit(&g_wm, b1.x + 1, b1.y + 1).kind == SX_HIT_TASK_BUTTON);
    CHECK(sx_wm_task_button_rect(&g_wm, 2).w == 0);
    CHECK(sx_wm_hit(&g_wm, 1590, 990).kind == SX_HIT_TASKBAR);
}

static void test_wm_close(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    int b = open_one("B");
    CHECK(sx_wm_close(&g_wm, b) == 0);
    CHECK(g_wm.count == 1 && sx_wm_focused(&g_wm)->id == a);
    CHECK(sx_wm_close(&g_wm, b) == -1);
    CHECK(sx_wm_close(&g_wm, a) == 0);
    CHECK(sx_wm_focused(&g_wm) == NULL);
    int c = open_one("C");
    CHECK(c > b); /* ids are never reused */
}

static void test_wm_full_and_bad_args(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    for (int i = 0; i < SX_WM_MAX_WINDOWS; i++)
    {
        CHECK(open_one("W") > 0);
    }
    CHECK(open_one("one too many") == -1);
    CHECK(sx_wm_open(&g_wm, NULL, SX_CONTENT_TERMINAL, NULL, 10, 10, 1.0f, 0) == -1);
    sx_wm_init(&g_wm, 1600, 1000);
    CHECK(sx_wm_open(&g_wm, "Z", SX_CONTENT_TERMINAL, NULL, 0, 10, 1.0f, 0) == -1);
    CHECK(sx_wm_open(&g_wm, "Z", SX_CONTENT_TERMINAL, NULL, 10, 10, 0.0f, 0) == -1);
}

static void test_wm_long_title_is_cut(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A title that is much longer than thirty-two characters");
    CHECK(strlen(sx_wm_find(&g_wm, a)->title) == SX_WM_TITLE_MAX);
}

static void test_wm_minimize_and_back_from_taskbar(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    int b = open_one("B");
    SxRect mn = sx_wm_box_rect(sx_wm_find(&g_wm, b), SX_HIT_MINIMIZE);
    SxHit h = sx_wm_mouse_down(&g_wm, mn.x + 1, mn.y + 1, 1);
    CHECK(h.kind == SX_HIT_MINIMIZE);
    CHECK(sx_wm_find(&g_wm, b)->minimized);
    CHECK(sx_wm_focused(&g_wm)->id == a); /* the keyboard goes to the next window */
    /* A minimised window is not hit where it was. */
    CHECK(sx_wm_hit(&g_wm, 100, 100).window_id == a);
    /* B's taskbar button (second opened) brings it back in front. */
    SxRect tb = sx_wm_task_button_rect(&g_wm, 1);
    h = sx_wm_mouse_down(&g_wm, tb.x + 1, tb.y + 1, 1);
    CHECK(h.kind == SX_HIT_TASK_BUTTON && h.window_id == b);
    CHECK(!sx_wm_find(&g_wm, b)->minimized);
    CHECK(sx_wm_focused(&g_wm)->id == b);
}

static void test_wm_all_minimized_no_focus(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    CHECK(sx_wm_minimize(&g_wm, a) == 0);
    CHECK(sx_wm_focused(&g_wm) == NULL);
}

static void test_wm_maximize_fits_font_and_restores(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    SxWindow *w = sx_wm_find(&g_wm, a);
    const SxRect before = w->frame;
    CHECK(sx_wm_toggle_maximize(&g_wm, a) == 0);
    CHECK(w->maximized);
    /* The frame is the desktop above the taskbar. */
    CHECK(w->frame.x == 0 && w->frame.y == 0 && w->frame.w == 1600);
    CHECK(w->frame.h == 1000 - SX_WM_TASKBAR_H);
    /* Contents 640 x 200 at the largest scale that fits 1596 x 942: 1596/640 = 2.49375. */
    CHECK(w->scale > 2.49f && w->scale < 2.50f);
    SxRect c = sx_wm_content_rect(w);
    CHECK(c.w == 1596 && c.x == SX_WM_BORDER); /* fills the width, centred in height */
    CHECK(c.y > SX_WM_BORDER + SX_WM_TITLE_H);
    /* A maximised window does not drag. */
    (void)sx_wm_mouse_down(&g_wm, 100, 10, 1);
    CHECK(!sx_wm_mouse_move(&g_wm, 300, 300));
    sx_wm_mouse_up(&g_wm);
    /* The maximise box again puts it back as before. */
    CHECK(sx_wm_toggle_maximize(&g_wm, a) == 0);
    CHECK(!w->maximized && w->scale == 2.0f);
    CHECK(w->frame.x == before.x && w->frame.y == before.y && w->frame.w == before.w);
}

static void test_wm_desktop_resize_refits_maximized(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    (void)sx_wm_toggle_maximize(&g_wm, a);
    sx_wm_resize_desktop(&g_wm, 1000, 800);
    SxWindow *w = sx_wm_find(&g_wm, a);
    CHECK(w->frame.w == 1000 && w->frame.h == 800 - SX_WM_TASKBAR_H);
    CHECK(sx_wm_content_rect(w).w <= 1000 - (2 * SX_WM_BORDER));
}

static void test_wm_double_click_title_default_size(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    SxWindow *w = sx_wm_find(&g_wm, a);
    (void)sx_wm_toggle_maximize(&g_wm, a);
    SxHit h = sx_wm_mouse_down(&g_wm, 100, 10, 2); /* double click on the title bar */
    sx_wm_mouse_up(&g_wm);
    CHECK(h.kind == SX_HIT_TITLE);
    CHECK(!w->maximized && w->scale == 2.0f);
    CHECK(w->frame.w == 1280 + (2 * SX_WM_BORDER));
    CHECK(w->frame.x == 20 && w->frame.y == 20); /* back where it was before maximising */
    CHECK(sx_wm_content_rect(w).w == 1280);
}

static void test_wm_default_size_stays_above_taskbar(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    SxWindow *w = sx_wm_find(&g_wm, a);
    w->frame.y = 900; /* as if dragged low */
    CHECK(sx_wm_default_size(&g_wm, a) == 0);
    CHECK(w->frame.y + w->frame.h <= 1000 - SX_WM_TASKBAR_H);
}

static void test_wm_start_menu(void)
{
    static const char *const items[] = {"Console", "Other"};
    sx_wm_init(&g_wm, 1600, 1000);
    sx_wm_set_menu(&g_wm, items, 2, NULL);
    SxRect m = sx_wm_menu_rect(&g_wm);
    CHECK(m.h == 2 * SX_WM_MENU_ITEM_H && m.y + m.h == 1000 - SX_WM_TASKBAR_H);
    /* Closed: the place of the menu is desktop. */
    CHECK(sx_wm_hit(&g_wm, m.x + 5, m.y + 5).kind == SX_HIT_DESKTOP);
    SxRect sb = sx_wm_new_button_rect(&g_wm);
    CHECK(sx_wm_mouse_down(&g_wm, sb.x + 1, sb.y + 1, 1).kind == SX_HIT_START);
    CHECK(g_wm.menu_open);
    SxHit h = sx_wm_mouse_down(&g_wm, m.x + 5, m.y + SX_WM_MENU_ITEM_H + 5, 1);
    CHECK(h.kind == SX_HIT_MENU_ITEM && h.item == 1);
    CHECK(!g_wm.menu_open); /* choosing an item closes it */
    (void)sx_wm_mouse_down(&g_wm, sb.x + 1, sb.y + 1, 1);
    (void)sx_wm_mouse_down(&g_wm, sb.x + 1, sb.y + 1, 1);
    CHECK(!g_wm.menu_open); /* Start again closes it */
    (void)sx_wm_mouse_down(&g_wm, sb.x + 1, sb.y + 1, 1);
    (void)sx_wm_mouse_down(&g_wm, 800, 400, 1);
    CHECK(!g_wm.menu_open); /* a click elsewhere closes it */
}

/* A dividing line above an item: the rows below it are lower, and a click on it is no item. */
static void test_wm_menu_line(void)
{
    static const char *const items[] = {"A", "B", "C"};
    static const bool lines[] = {false, false, true};
    sx_wm_init(&g_wm, 1600, 1000);
    sx_wm_set_menu(&g_wm, items, 3, lines);
    const SxRect m = sx_wm_menu_rect(&g_wm);
    CHECK(m.h == (3 * SX_WM_MENU_ITEM_H) + SX_WM_MENU_LINE_H);
    CHECK(m.y + m.h == 1000 - SX_WM_TASKBAR_H);
    const SxRect c = sx_wm_menu_item_rect(&g_wm, 2);
    CHECK(c.y == m.y + (2 * SX_WM_MENU_ITEM_H) + SX_WM_MENU_LINE_H && c.h == SX_WM_MENU_ITEM_H);
    CHECK(c.y + c.h == m.y + m.h);
    g_wm.menu_open = true;
    CHECK(sx_wm_hit(&g_wm, m.x + 5, c.y - SX_WM_MENU_LINE_H - 1).item == 1);
    const SxHit on = sx_wm_hit(&g_wm, m.x + 5, c.y - SX_WM_MENU_LINE_H);
    CHECK(on.kind == SX_HIT_MENU_ITEM && on.item == -1);
    CHECK(sx_wm_hit(&g_wm, m.x + 5, c.y - 1).item == -1);
    CHECK(sx_wm_hit(&g_wm, m.x + 5, c.y).item == 2);
    CHECK(sx_wm_hit(&g_wm, m.x + 5, c.y + c.h - 1).item == 2);
    CHECK(sx_wm_menu_item_rect(&g_wm, 3).h == 0);
}

/* A box that is turned off has no width and its place is title bar. */
static void test_wm_boxes(void)
{
    sx_wm_init(&g_wm, 1000, 600);
    const int id = sx_wm_open(&g_wm, "p", SX_CONTENT_PROGRAM, NULL, 300, 100, 1.0f, 0);
    const SxRect close = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_CLOSE);
    const SxRect mx = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_MAXIMIZE);
    CHECK(sx_wm_set_boxes(&g_wm, id, true, false, false) == 0);
    CHECK(sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_CLOSE).w == 0);
    CHECK(sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_MAXIMIZE).w == 0);
    CHECK(sx_wm_hit(&g_wm, close.x + 2, close.y + 2).kind == SX_HIT_TITLE);
    CHECK(sx_wm_hit(&g_wm, mx.x + 2, mx.y + 2).kind == SX_HIT_TITLE);
    const SxRect mn = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_MINIMIZE);
    CHECK(mn.w == SX_WM_BOX);
    CHECK(sx_wm_hit(&g_wm, mn.x + 2, mn.y + 2).kind == SX_HIT_MINIMIZE);
    CHECK(sx_wm_set_boxes(&g_wm, 999, true, true, true) == -1);
}

/* A program's resizable window: 300 x 100 at scale 1 and (20, 20), 100 x 50 to 500 x 400. */
static SxWindow *open_resizable(float scale)
{
    sx_wm_init(&g_wm, 1000, 600);
    const int id = sx_wm_open(&g_wm, "p", SX_CONTENT_PROGRAM, NULL, 300, 100, scale, 0);
    CHECK(sx_wm_set_resizable(&g_wm, id, 100, 50, 500, 400) == 0);
    return sx_wm_find(&g_wm, id);
}

static void test_wm_set_resizable_bad_args(void)
{
    const SxWindow *w = open_resizable(1.0f);
    CHECK(w->base_w == 300 && w->base_h == 100); /* marking does not change the size */
    CHECK(sx_wm_set_resizable(&g_wm, 999, 1, 1, 2, 2) == -1);
    CHECK(sx_wm_set_resizable(&g_wm, w->id, 0, 1, 2, 2) == -1);
    CHECK(sx_wm_set_resizable(&g_wm, w->id, 1, 0, 2, 2) == -1);
    CHECK(sx_wm_set_resizable(&g_wm, w->id, 3, 1, 2, 2) == -1);
    CHECK(sx_wm_set_resizable(&g_wm, w->id, 1, 3, 2, 2) == -1);
    CHECK(sx_wm_set_resizable(NULL, w->id, 1, 1, 2, 2) == -1);
    CHECK(w->min_w == 100 && w->max_h == 400); /* a refused call changes nothing */
}

static void test_wm_resize_hit(void)
{
    const SxWindow *w = open_resizable(1.0f);
    const SxRect f = w->frame;
    const int right = f.x + f.w;
    const int bottom = f.y + f.h;
    CHECK(sx_wm_hit(&g_wm, right - 1, f.y + 60).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, right - SX_WM_GRIP, f.y + 60).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, right - SX_WM_GRIP - 1, f.y + 60).kind == SX_HIT_CONTENT);
    CHECK(sx_wm_hit(&g_wm, f.x + 50, bottom - 1).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, f.x + 50, bottom - SX_WM_GRIP - 1).kind == SX_HIT_CONTENT);
    CHECK(sx_wm_hit(&g_wm, right - 1, bottom - 1).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, right - 1, bottom - 1).window_id == w->id);
    CHECK(sx_wm_hit(&g_wm, right, f.y + 60).kind == SX_HIT_DESKTOP);
    CHECK(sx_wm_hit(&g_wm, right - 1, f.y + 5).kind == SX_HIT_TITLE); /* title bar stays title */
    CHECK(sx_wm_hit(&g_wm, f.x, f.y + 60).kind == SX_HIT_CONTENT);    /* not the left border */
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    CHECK(sx_wm_hit(&g_wm, 999, 300).kind == SX_HIT_CONTENT); /* not when maximised */
    sx_wm_init(&g_wm, 1000, 600); /* nor a window that is not resizable */
    (void)sx_wm_open(&g_wm, "q", SX_CONTENT_PROGRAM, NULL, 300, 100, 1.0f, 0);
    CHECK(sx_wm_hit(&g_wm, right - 1, bottom - 1).kind == SX_HIT_CONTENT);
    (void)sx_wm_mouse_down(&g_wm, right - 1, bottom - 1, 1);
    CHECK(!sx_wm_mouse_move(&g_wm, right + 50, bottom + 50));
}

static void test_wm_resize_drag(void)
{
    const SxWindow *w = open_resizable(1.0f);
    int right = w->frame.x + w->frame.w;
    int bottom = w->frame.y + w->frame.h;
    /* The corner changes both; the top left corner and the scale stay. */
    CHECK(sx_wm_mouse_down(&g_wm, right - 1, bottom - 1, 1).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_mouse_move(&g_wm, right + 39, bottom + 29));
    CHECK(w->base_w == 340 && w->base_h == 130 && w->scale == 1.0f);
    CHECK(w->frame.x == 20 && w->frame.y == 20);
    CHECK(w->frame.w == 340 + (2 * SX_WM_BORDER));
    CHECK(w->frame.h == 130 + SX_WM_TITLE_H + (2 * SX_WM_BORDER));
    CHECK(sx_wm_mouse_move(&g_wm, 5000, 5000)); /* the limits */
    CHECK(w->base_w == 500 && w->base_h == 400);
    CHECK(sx_wm_mouse_move(&g_wm, -5000, -5000));
    CHECK(w->base_w == 100 && w->base_h == 50);
    CHECK(w->frame.x == 20 && w->frame.y == 20);
    sx_wm_mouse_up(&g_wm);
    CHECK(!sx_wm_mouse_move(&g_wm, 300, 300));
    CHECK(w->base_w == 100 && w->base_h == 50);
    /* The right border changes only the width, the bottom border only the height. */
    right = w->frame.x + w->frame.w;
    bottom = w->frame.y + w->frame.h;
    (void)sx_wm_mouse_down(&g_wm, right - 1, w->frame.y + 30, 1);
    CHECK(sx_wm_mouse_move(&g_wm, right + 9, 500));
    CHECK(w->base_w == 110 && w->base_h == 50);
    sx_wm_mouse_up(&g_wm);
    (void)sx_wm_mouse_down(&g_wm, w->frame.x + 30, bottom - 1, 1);
    CHECK(sx_wm_mouse_move(&g_wm, 900, bottom + 9));
    CHECK(w->base_w == 110 && w->base_h == 60);
    sx_wm_mouse_up(&g_wm);
    /* A title bar drag after a resize moves and does not resize. */
    (void)sx_wm_mouse_down(&g_wm, w->frame.x + 10, w->frame.y + 5, 1);
    CHECK(sx_wm_mouse_move(&g_wm, 210, 105));
    CHECK(w->frame.x == 200 && w->frame.y == 100 && w->base_w == 110 && w->base_h == 60);
    sx_wm_mouse_up(&g_wm);
}

static void test_wm_resize_drag_at_scale_2(void)
{
    const SxWindow *w = open_resizable(2.0f);
    const int right = w->frame.x + w->frame.w;
    (void)sx_wm_mouse_down(&g_wm, right - 1, w->frame.y + 60, 1);
    CHECK(sx_wm_mouse_move(&g_wm, right + 39, w->frame.y + 60));
    CHECK(w->base_w == 320 && w->base_h == 100 && w->scale == 2.0f); /* 40 pixels = 20 */
    CHECK(sx_wm_content_rect(w).w == 640);
}

/* A resize drag ends when the window is maximised or hidden under it. */
static void test_wm_resize_drag_ends(void)
{
    const SxWindow *w = open_resizable(1.0f);
    const int right = w->frame.x + w->frame.w;
    (void)sx_wm_mouse_down(&g_wm, right - 1, w->frame.y + 60, 1);
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    CHECK(!sx_wm_mouse_move(&g_wm, right + 39, 60));
    CHECK(w->frame.w == 1000);
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    (void)sx_wm_mouse_down(&g_wm, right - 1, w->frame.y + 60, 1);
    CHECK(sx_wm_set_hidden(&g_wm, w->id, true) == 0);
    CHECK(!sx_wm_mouse_move(&g_wm, right + 39, 60));
    CHECK(w->base_w == 300);
}

static void test_wm_resizable_double_click_opening_size(void)
{
    const SxWindow *w = open_resizable(1.0f);
    const int right = w->frame.x + w->frame.w;
    (void)sx_wm_mouse_down(&g_wm, right - 1, w->frame.y + 60, 1);
    (void)sx_wm_mouse_move(&g_wm, right + 99, 60);
    sx_wm_mouse_up(&g_wm);
    CHECK(w->base_w == 400);
    (void)sx_wm_mouse_down(&g_wm, w->frame.x + 50, w->frame.y + 5, 2);
    CHECK(w->base_w == 300 && w->base_h == 100 && w->frame.w == 300 + (2 * SX_WM_BORDER));
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    (void)sx_wm_mouse_down(&g_wm, 50, 5, 2); /* from maximised too */
    CHECK(!w->maximized && w->base_w == 300 && w->base_h == 100);
    CHECK(w->frame.x == 20 && w->frame.y == 20 && w->frame.w == 300 + (2 * SX_WM_BORDER));
}

static void test_wm_resizable_maximize(void)
{
    SxWindow *w = open_resizable(1.0f);
    const SxRect before = w->frame;
    CHECK(sx_wm_set_resizable(&g_wm, w->id, 100, 50, 2000, 400) == 0);
    CHECK(sx_wm_toggle_maximize(&g_wm, w->id) == 0);
    CHECK(w->maximized && w->scale == 1.0f);
    CHECK(w->frame.x == 0 && w->frame.y == 0 && w->frame.w == 1000);
    CHECK(w->frame.h == 600 - SX_WM_TASKBAR_H);
    /* Inner size 996 x 544; the height limit is 400, centred. */
    CHECK(w->base_w == 996 && w->base_h == 400);
    const SxRect c = sx_wm_content_rect(w);
    CHECK(c.x == SX_WM_BORDER && c.w == 996 && c.h == 400);
    CHECK(c.y == SX_WM_BORDER + SX_WM_TITLE_H + 72);
    sx_wm_resize_desktop(&g_wm, 800, 400);
    CHECK(w->frame.w == 800 && w->frame.h == 400 - SX_WM_TASKBAR_H && w->scale == 1.0f);
    CHECK(w->base_w == 796 && w->base_h == 344);
    sx_wm_resize_desktop(&g_wm, 1000, 600); /* and larger again */
    CHECK(w->base_w == 996 && w->base_h == 400);
    CHECK(sx_wm_toggle_maximize(&g_wm, w->id) == 0);
    CHECK(!w->maximized && w->base_w == 300 && w->base_h == 100 && w->scale == 1.0f);
    CHECK(memcmp(&w->frame, &before, sizeof before) == 0);
    /* At scale 2 the base size is half the inner size. */
    w = open_resizable(2.0f);
    (void)sx_wm_set_resizable(&g_wm, w->id, 100, 50, 2000, 2000);
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    CHECK(w->scale == 2.0f && w->base_w == 498 && w->base_h == 272);
}

/* A window marked resizable while it is maximised goes from the fitted scale to its own. */
static void test_wm_set_resizable_while_maximized(void)
{
    sx_wm_init(&g_wm, 1000, 600);
    const int id = sx_wm_open(&g_wm, "p", SX_CONTENT_PROGRAM, NULL, 300, 100, 1.0f, 0);
    (void)sx_wm_toggle_maximize(&g_wm, id);
    const SxWindow *w = sx_wm_find(&g_wm, id);
    CHECK(w->scale > 3.0f && w->base_w == 300); /* by scale, as every window not marked */
    CHECK(sx_wm_set_resizable(&g_wm, id, 100, 50, 2000, 2000) == 0);
    CHECK(w->scale == 1.0f && w->base_w == 996 && w->base_h == 544);
    (void)sx_wm_toggle_maximize(&g_wm, id);
    CHECK(w->base_w == 300 && w->base_h == 100 && w->scale == 1.0f);
}

static void test_wm_move_resize(void)
{
    const SxWindow *w = open_resizable(1.0f);
    CHECK(sx_wm_move_resize(&g_wm, w->id, 70, 80, 200, 150) == 0);
    CHECK(w->frame.x == 70 && w->frame.y == 80 && w->base_w == 200 && w->base_h == 150);
    CHECK(w->frame.w == 200 + (2 * SX_WM_BORDER));
    CHECK(w->frame.h == 150 + SX_WM_TITLE_H + (2 * SX_WM_BORDER));
    CHECK(sx_wm_move_resize(&g_wm, w->id, 5000, 5000, 900, 10) == 0); /* both limits */
    CHECK(w->frame.x == 1000 - 40 && w->frame.y == 600 - SX_WM_TASKBAR_H - SX_WM_TITLE_H);
    CHECK(w->base_w == 500 && w->base_h == 50);
    /* The left limit uses the new width. */
    CHECK(sx_wm_move_resize(&g_wm, w->id, -5000, -5000, 200, 60) == 0);
    CHECK(w->frame.y == 0 && w->frame.x + w->frame.w == 40 && w->base_w == 200);
    const SxRect f = w->frame;
    CHECK(sx_wm_move_resize(&g_wm, w->id, 1, 1, 0, 10) == -1);
    CHECK(sx_wm_move_resize(&g_wm, w->id, 1, 1, 10, -1) == -1);
    CHECK(sx_wm_move_resize(&g_wm, 999, 1, 1, 10, 10) == -1);
    CHECK(memcmp(&w->frame, &f, sizeof f) == 0);
    (void)sx_wm_toggle_maximize(&g_wm, w->id);
    CHECK(sx_wm_move_resize(&g_wm, w->id, 1, 1, 200, 60) == -1);
    CHECK(w->frame.w == 1000);
    /* A window the user may not resize: the program may, with no limits of its own. */
    sx_wm_init(&g_wm, 1000, 600);
    const int id = sx_wm_open(&g_wm, "q", SX_CONTENT_PROGRAM, NULL, 300, 100, 1.0f, 0);
    CHECK(sx_wm_move_resize(&g_wm, id, 10, 10, 320, 20) == 0);
    CHECK(sx_wm_find(&g_wm, id)->base_w == 320 && sx_wm_find(&g_wm, id)->base_h == 20);
}

/* sx_wm_place: x, y, w, h are the frame on the desktop, as a person places and sizes it. */
static void test_wm_place(void)
{
    /* A resizable window keeps its scale; the contents take what is inside the frame. */
    const SxWindow *w = open_resizable(2.0f);
    CHECK(sx_wm_place(&g_wm, w->id, 30, 40, 404 + (2 * SX_WM_BORDER),
                      300 + SX_WM_TITLE_H + (2 * SX_WM_BORDER)) == 0);
    CHECK(w->frame.x == 30 && w->frame.y == 40 && w->scale == 2.0f);
    CHECK(w->base_w == 202 && w->base_h == 150);
    CHECK(w->frame.w == 404 + (2 * SX_WM_BORDER));
    /* A window the user may not resize (a terminal) gets the largest scale that fits. */
    sx_wm_init(&g_wm, 1920, 1080);
    const int t = open_one("TERM 1"); /* 640 x 200 contents */
    const SxWindow *tw = sx_wm_find(&g_wm, t);
    CHECK(sx_wm_place(&g_wm, t, 100, 50, 960 + (2 * SX_WM_BORDER),
                      600 + SX_WM_TITLE_H + (2 * SX_WM_BORDER)) == 0);
    CHECK(tw->scale == 1.5f && tw->base_w == 640 && tw->base_h == 200);
    CHECK(tw->frame.x == 100 && tw->frame.y == 50);
    CHECK(tw->frame.w == 960 + (2 * SX_WM_BORDER));
    CHECK(tw->frame.h == 300 + SX_WM_TITLE_H + (2 * SX_WM_BORDER)); /* the width decided */
    /* Refused: no such window, no room for contents, a maximised window. */
    const SxRect f = tw->frame;
    CHECK(sx_wm_place(&g_wm, 999, 0, 0, 500, 500) == -1);
    CHECK(sx_wm_place(&g_wm, t, 0, 0, 2 * SX_WM_BORDER, 500) == -1);
    CHECK(sx_wm_place(&g_wm, t, 0, 0, 500, SX_WM_TITLE_H + (2 * SX_WM_BORDER)) == -1);
    CHECK(memcmp(&tw->frame, &f, sizeof f) == 0);
    (void)sx_wm_toggle_maximize(&g_wm, t);
    CHECK(sx_wm_place(&g_wm, t, 0, 0, 500, 500) == -1);
}

static void test_wm_hidden(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int a = open_one("A");
    const int b = open_one("B");
    const int c = open_one("C");
    CHECK(sx_wm_set_hidden(&g_wm, 999, true) == -1);
    CHECK(sx_wm_set_hidden(&g_wm, c, true) == 0);
    CHECK(sx_wm_focused(&g_wm)->id == b);
    CHECK(sx_wm_hit(&g_wm, 100, 100).window_id == b);
    /* Buttons keep no gap when the first window is the hidden one. */
    CHECK(sx_wm_set_hidden(&g_wm, c, false) == 0);
    CHECK(sx_wm_set_hidden(&g_wm, a, true) == 0);
    CHECK(sx_wm_task_window(&g_wm, 0) == sx_wm_find(&g_wm, b));
    CHECK(sx_wm_task_window(&g_wm, 1) == sx_wm_find(&g_wm, c));
    CHECK(sx_wm_task_window(&g_wm, 2) == NULL);
    CHECK(sx_wm_task_button_rect(&g_wm, 1).w > 0 && sx_wm_task_button_rect(&g_wm, 2).w == 0);
    const SxRect b0 = sx_wm_task_button_rect(&g_wm, 0);
    CHECK(sx_wm_hit(&g_wm, b0.x + 1, b0.y + 1).window_id == b);
    (void)sx_wm_raise(&g_wm, a); /* raising does not show it */
    CHECK(sx_wm_focused(&g_wm)->id == c);
    /* Showing brings it back in front, also when minimised; showing again changes nothing. */
    (void)sx_wm_minimize(&g_wm, a);
    CHECK(sx_wm_set_hidden(&g_wm, a, false) == 0);
    CHECK(sx_wm_focused(&g_wm)->id == a && sx_wm_task_window(&g_wm, 0)->id == a);
    (void)sx_wm_raise(&g_wm, b);
    CHECK(sx_wm_set_hidden(&g_wm, a, false) == 0);
    CHECK(sx_wm_focused(&g_wm)->id == b);
    (void)sx_wm_set_hidden(&g_wm, a, true);
    (void)sx_wm_set_hidden(&g_wm, b, true);
    (void)sx_wm_set_hidden(&g_wm, c, true);
    CHECK(sx_wm_focused(&g_wm) == NULL);
    CHECK(sx_wm_task_button_rect(&g_wm, 0).w == 0);
}

static void test_wm_hidden_stops_drag(void)
{
    const SxWindow *w = open_resizable(1.0f);
    (void)sx_wm_mouse_down(&g_wm, 30, 25, 1);
    (void)sx_wm_set_hidden(&g_wm, w->id, true);
    CHECK(!sx_wm_mouse_move(&g_wm, 300, 300));
    CHECK(w->frame.x == 20);
}

static void test_wm_set_title(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int a = open_one("A");
    const SxWindow *w = sx_wm_find(&g_wm, a);
    CHECK(sx_wm_set_title(&g_wm, a, "New") == 0 && strcmp(w->title, "New") == 0);
    CHECK(sx_wm_set_title(&g_wm, a, NULL) == -1 && strcmp(w->title, "New") == 0);
    CHECK(sx_wm_set_title(&g_wm, 999, "X") == -1);
    CHECK(sx_wm_set_title(&g_wm, a, "") == 0 && w->title[0] == '\0');
    /* 32 bytes fit whole: 30 letters and one two-byte character (a-ring, C3 A5). */
    CHECK(sx_wm_set_title(&g_wm, a, "123456789012345678901234567890\xC3\xA5") == 0);
    CHECK(strlen(w->title) == 32);
    /* The character at bytes 32 and 33 does not fit and is left out whole. */
    CHECK(sx_wm_set_title(&g_wm, a, "1234567890123456789012345678901\xC3\xA5") == 0);
    CHECK(strcmp(w->title, "1234567890123456789012345678901") == 0);
    /* The same for sx_wm_open, with a three-byte character (E2 82 AC) cut after its second. */
    const int b = open_one("123456789012345678901234567890\xE2\x82\xAC tail");
    CHECK(strcmp(sx_wm_find(&g_wm, b)->title, "123456789012345678901234567890") == 0);
}

/* A window of another session than the one shown: not drawn, not hit, no keyboard, no button. It
 * is as it was when its session is shown again. */
static void test_wm_sessions(void)
{
    int dummy = 0;
    sx_wm_init(&g_wm, 1600, 1000);
    sx_wm_show_session(&g_wm, 1);
    const int a = sx_wm_open(&g_wm, "A", SX_CONTENT_TERMINAL, &dummy, 640, 200, 2.0f, 1);
    const int b = sx_wm_open(&g_wm, "B", SX_CONTENT_TERMINAL, &dummy, 640, 200, 2.0f, 1);
    const int c = sx_wm_open(&g_wm, "C", SX_CONTENT_TERMINAL, &dummy, 640, 200, 2.0f, 2);
    CHECK(g_wm.count == 3 && sx_wm_focused(&g_wm)->id == b);
    CHECK(sx_wm_is_shown(&g_wm, sx_wm_find(&g_wm, a)) && !sx_wm_is_shown(&g_wm, sx_wm_find(&g_wm, c)));
    const SxRect frame = sx_wm_find(&g_wm, c)->frame;
    CHECK(sx_wm_hit(&g_wm, frame.x + 5, frame.y + 5).window_id != c);
    CHECK(sx_wm_task_window(&g_wm, 1)->id == b && sx_wm_task_window(&g_wm, 2) == NULL);
    CHECK(sx_wm_task_button_rect(&g_wm, 1).w > 0 && sx_wm_task_button_rect(&g_wm, 2).w == 0);
    CHECK(sx_wm_raise(&g_wm, c) == 0 && sx_wm_focused(&g_wm)->id == b); /* raised, not shown */
    CHECK(sx_wm_set_hidden(&g_wm, c, true) == 0 && sx_wm_set_hidden(&g_wm, c, false) == 0);
    CHECK(sx_wm_focused(&g_wm)->id == b);
    /* A drag that is under way ends, and the menu closes. */
    const SxRect title = sx_wm_find(&g_wm, b)->frame;
    (void)sx_wm_mouse_down(&g_wm, title.x + 30, title.y + 5, 1);
    g_wm.menu_open = true;
    sx_wm_show_session(&g_wm, 2);
    CHECK(!sx_wm_mouse_move(&g_wm, 500, 500) && !g_wm.menu_open);
    CHECK(sx_wm_focused(&g_wm)->id == c && sx_wm_task_window(&g_wm, 1) == NULL);
    CHECK(sx_wm_minimize(&g_wm, c) == 0 && sx_wm_focused(&g_wm) == NULL);
    sx_wm_show_session(&g_wm, 0); /* the log-in page: nobody's windows */
    CHECK(sx_wm_focused(&g_wm) == NULL && sx_wm_task_window(&g_wm, 0) == NULL);
    CHECK(sx_wm_hit(&g_wm, title.x + 30, title.y + 5).kind == SX_HIT_DESKTOP);
    sx_wm_show_session(&g_wm, 1);
    CHECK(sx_wm_focused(&g_wm)->id == b && sx_wm_find(&g_wm, b)->frame.x == title.x);
}

/* A window that takes no keyboard (the on-screen keyboard): in front after a click, but the
 * window below it keeps the keyboard. */
static void test_wm_no_focus(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int term = open_one("TERM 1");
    const int kb = sx_wm_open(&g_wm, "KEYS", SX_CONTENT_KEYBOARD, NULL, 300, 100, 1.0f, 0);
    CHECK(sx_wm_set_no_focus(&g_wm, kb, true) == 0);
    CHECK(sx_wm_focused(&g_wm)->id == term);
    const SxRect f = sx_wm_find(&g_wm, kb)->frame;
    CHECK(sx_wm_mouse_down(&g_wm, f.x + 50, f.y + f.h - 10, 1).kind == SX_HIT_CONTENT);
    sx_wm_mouse_up(&g_wm);
    CHECK(g_wm.windows[g_wm.count - 1].id == kb); /* raised */
    CHECK(sx_wm_focused(&g_wm)->id == term);
    CHECK(sx_wm_set_no_focus(&g_wm, 999, true) == -1);
    /* Only a no-focus window on the desktop: nothing has the keyboard. */
    CHECK(sx_wm_close(&g_wm, term) == 0);
    CHECK(sx_wm_focused(&g_wm) == NULL);
}

/* The keyboard box: on a window that asks for it, left of the minimise box. */
static void test_wm_keyboard_box(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int id = open_one("TERM 1");
    CHECK(sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_KEYBOARD).w == 0);
    CHECK(sx_wm_set_keyboard_box(&g_wm, id, true) == 0);
    const SxRect kb = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_KEYBOARD);
    const SxRect mn = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_MINIMIZE);
    CHECK(kb.w == SX_WM_BOX && kb.x + kb.w < mn.x && kb.y == mn.y);
    CHECK(sx_wm_hit(&g_wm, kb.x + 2, kb.y + 2).kind == SX_HIT_KEYBOARD);
    CHECK(sx_wm_set_keyboard_box(&g_wm, 999, true) == -1);
}

/* A window's menu box (the Terminal menu of a terminal window): left of the keyboard box. A
 * click on it is SX_HIT_WINDOW_MENU; the menu it opens hangs under the box, an item per row; a
 * greyed item hits as -1; any other click closes it. */
static void test_wm_window_menu(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int id = open_one("TERM 1");
    CHECK(sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_WINDOW_MENU).w == 0);
    CHECK(sx_wm_set_keyboard_box(&g_wm, id, true) == 0);
    CHECK(sx_wm_set_menu_box(&g_wm, id, true) == 0);
    CHECK(sx_wm_set_menu_box(&g_wm, 999, true) == -1);
    const SxRect mb = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_WINDOW_MENU);
    const SxRect kb = sx_wm_box_rect(sx_wm_find(&g_wm, id), SX_HIT_KEYBOARD);
    CHECK(mb.w == SX_WM_BOX && mb.x + mb.w < kb.x && mb.y == kb.y);
    CHECK(sx_wm_mouse_down(&g_wm, mb.x + 2, mb.y + 2, 1).kind == SX_HIT_WINDOW_MENU);
    CHECK(!g_wm.popup_open);
    static const char *const items[] = {"TDV 2200", "VT100", "Later"};
    const bool checked[] = {true, false, false};
    const bool greyed[] = {false, false, true};
    CHECK(sx_wm_popup_open(&g_wm, id, items, checked, greyed, 3) == 0);
    CHECK(sx_wm_popup_open(&g_wm, 999, items, checked, greyed, 3) == -1);
    CHECK(g_wm.popup_open && g_wm.popup_window == id && g_wm.popup_count == 3);
    const SxRect pr = sx_wm_popup_rect(&g_wm);
    CHECK(pr.y >= mb.y + mb.h && pr.h >= 3 * SX_WM_MENU_ITEM_H);
    const SxRect r1 = sx_wm_popup_item_rect(&g_wm, 1);
    SxHit h = sx_wm_hit(&g_wm, r1.x + 4, r1.y + 4);
    CHECK(h.kind == SX_HIT_POPUP_ITEM && h.item == 1 && h.window_id == id);
    const SxRect r2 = sx_wm_popup_item_rect(&g_wm, 2);
    h = sx_wm_hit(&g_wm, r2.x + 4, r2.y + 4);
    CHECK(h.kind == SX_HIT_POPUP_ITEM && h.item == -1); /* greyed: not chosen */
    h = sx_wm_mouse_down(&g_wm, r1.x + 4, r1.y + 4, 1);
    CHECK(h.kind == SX_HIT_POPUP_ITEM && h.item == 1);
    CHECK(!g_wm.popup_open); /* a choice closes it */
    CHECK(sx_wm_popup_open(&g_wm, id, items, checked, greyed, 3) == 0);
    (void)sx_wm_mouse_down(&g_wm, 5, 900, 1); /* the desktop */
    CHECK(!g_wm.popup_open);
    CHECK(sx_wm_popup_open(&g_wm, id, items, checked, greyed, 3) == 0);
    CHECK(sx_wm_close(&g_wm, id) == 0);
    CHECK(!g_wm.popup_open); /* its window went */
}

/* A window of a program that changes the whole system (the Services tool) wears the system
 * band, as the system's question boxes do, but stays a window: not a box, not moved. A plain
 * window and a program's question box do not wear it. */
static void test_wm_system_band(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const int plain = sx_wm_open(&g_wm, "plain", SX_CONTENT_PROGRAM, NULL, 400, 300, 1.0f, 0);
    const int tool = sx_wm_open(&g_wm, "Services", SX_CONTENT_PROGRAM, NULL, 400, 300, 1.0f, 0);
    const int sys = sx_wm_open(&g_wm, "ask", SX_CONTENT_PROGRAM, NULL, 200, 100, 1.0f, 0);
    const int ask = sx_wm_open(&g_wm, "ask2", SX_CONTENT_PROGRAM, NULL, 200, 100, 1.0f, 0);
    const SxRect before = sx_wm_find(&g_wm, tool)->frame;
    CHECK(sx_wm_set_system_band(&g_wm, tool, true) == 0);
    CHECK(sx_wm_set_system_band(&g_wm, 999, true) == -1);
    CHECK(sx_wm_set_box(&g_wm, sys, 0, true) == 0);
    CHECK(sx_wm_set_box(&g_wm, ask, plain, false) == 0);
    const SxWindow *t = sx_wm_find(&g_wm, tool);
    CHECK(!t->system_box && !t->question && t->box_of == 0);
    CHECK(t->frame.x == before.x && t->frame.y == before.y);
    CHECK(sx_wm_has_system_band(t));
    CHECK(sx_wm_has_system_band(sx_wm_find(&g_wm, sys)));
    CHECK(!sx_wm_has_system_band(sx_wm_find(&g_wm, plain)));
    CHECK(!sx_wm_has_system_band(sx_wm_find(&g_wm, ask)));
    CHECK(!sx_wm_has_system_band(NULL));
    CHECK(sx_wm_set_system_band(&g_wm, tool, false) == 0 && !sx_wm_has_system_band(t));
}

/* Locked: the taskbar, the start menu and windows not set unlocked do not react; a system box
 * opens in the middle of the work area. */
static void test_wm_locked(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    const char *items[] = {"Terminal"};
    sx_wm_set_menu(&g_wm, items, 1, NULL);
    const int back = sx_wm_open(&g_wm, "back", SX_CONTENT_PROGRAM, NULL, 400, 300, 1.0f, 0);
    const int sys = sx_wm_open(&g_wm, "SINTRAN: Log out", SX_CONTENT_PROGRAM, NULL, 200, 100,
                               1.0f, 0);
    CHECK(sx_wm_set_box(&g_wm, sys, 0, true) == 0);
    const SxWindow *s = sx_wm_find(&g_wm, sys);
    CHECK(s->system_box && !s->question && s->box_of == 0);
    CHECK(s->frame.x + (s->frame.w / 2) == 800);
    CHECK(s->frame.y + (s->frame.h / 2) == (1000 - SX_WM_TASKBAR_H) / 2);
    const SxRect start = sx_wm_new_button_rect(&g_wm);
    (void)sx_wm_mouse_down(&g_wm, start.x + 2, start.y + 2, 1);
    CHECK(g_wm.menu_open);
    sx_wm_set_locked(&g_wm, true);
    CHECK(!g_wm.menu_open);
    CHECK(sx_wm_hit(&g_wm, start.x + 2, start.y + 2).kind == SX_HIT_DESKTOP);
    const SxWindow *b = sx_wm_find(&g_wm, back);
    const SxRect bc = sx_wm_content_rect(b);
    CHECK(sx_wm_hit(&g_wm, bc.x + 2, bc.y + 2).kind == SX_HIT_DESKTOP);
    CHECK(sx_wm_set_unlocked(&g_wm, sys, true) == 0);
    const SxRect sc = sx_wm_content_rect(sx_wm_find(&g_wm, sys));
    const SxHit h = sx_wm_hit(&g_wm, sc.x + 2, sc.y + 2);
    CHECK(h.kind == SX_HIT_CONTENT && h.window_id == sys);
    CHECK(!sx_wm_reacts(&g_wm, sx_wm_find(&g_wm, back)));
    sx_wm_set_locked(&g_wm, false);
    CHECK(sx_wm_reacts(&g_wm, sx_wm_find(&g_wm, back)));
    CHECK(sx_wm_hit(&g_wm, start.x + 2, start.y + 2).kind == SX_HIT_START);
}

/* PLAN O3: a terminal window (scalable, not resizable) takes its border too; the drag changes
 * the scale, never the base size, so the 80 x 25 screen and its font fill the window. */
static void test_wm_scale_drag(void)
{
    sx_wm_init(&g_wm, 2000, 1400);
    static int dummy;
    const int id = sx_wm_open(&g_wm, "t", SX_CONTENT_TERMINAL, &dummy, 640, 350, 1.0f, 0);
    CHECK(sx_wm_set_scalable(&g_wm, id, true) == 0);
    CHECK(sx_wm_set_scalable(&g_wm, 999, true) == -1);
    const SxWindow *w = sx_wm_find(&g_wm, id);
    const SxRect f = w->frame;
    const int right = f.x + f.w;
    const int bottom = f.y + f.h;
    CHECK(sx_wm_hit(&g_wm, right - 1, bottom - 1).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, right - 1, f.y + 60).kind == SX_HIT_RESIZE);
    CHECK(sx_wm_hit(&g_wm, f.x + 50, f.y + 60).kind == SX_HIT_CONTENT);
    /* The corner: 640 more across and 350 more down is scale 2. */
    (void)sx_wm_mouse_down(&g_wm, right - 1, bottom - 1, 1);
    CHECK(sx_wm_mouse_move(&g_wm, right - 1 + 640, bottom - 1 + 350));
    CHECK(w->base_w == 640 && w->base_h == 350);
    CHECK(w->scale > 1.99f && w->scale < 2.01f);
    CHECK(w->frame.x == f.x && w->frame.y == f.y);
    const SxRect c = sx_wm_content_rect(w);
    CHECK(c.w >= 1279 && c.w <= 1281 && c.h >= 699 && c.h <= 701);
    /* Only across: the width decides, the height follows. */
    sx_wm_mouse_up(&g_wm);
    const int r2 = w->frame.x + w->frame.w;
    (void)sx_wm_mouse_down(&g_wm, r2 - 1, w->frame.y + 60, 1);
    CHECK(sx_wm_mouse_move(&g_wm, r2 - 1 - 320, w->frame.y + 60));
    CHECK(w->scale > 1.49f && w->scale < 1.51f);
    /* Never smaller than SX_WM_MIN_SCALE. */
    CHECK(sx_wm_mouse_move(&g_wm, f.x + 10, w->frame.y + 60));
    CHECK(w->scale >= SX_WM_MIN_SCALE - 0.001f && w->scale <= SX_WM_MIN_SCALE + 0.001f);
    sx_wm_mouse_up(&g_wm);
    /* Off again: the border is content. */
    CHECK(sx_wm_set_scalable(&g_wm, id, false) == 0);
    CHECK(sx_wm_hit(&g_wm, w->frame.x + w->frame.w - 1, w->frame.y + 60).kind == SX_HIT_CONTENT);
}

const TestCase wm_tests[] = {
    {"wm_locked", test_wm_locked},
    {"wm_system_band", test_wm_system_band},
    {"wm_no_focus", test_wm_no_focus},
    {"wm_keyboard_box", test_wm_keyboard_box},
    {"wm_window_menu", test_wm_window_menu},
    {"wm_boxes", test_wm_boxes},
    {"wm_start_menu", test_wm_start_menu},
    {"wm_menu_line", test_wm_menu_line},
    {"wm_minimize_and_back_from_taskbar", test_wm_minimize_and_back_from_taskbar},
    {"wm_all_minimized_no_focus", test_wm_all_minimized_no_focus},
    {"wm_maximize_fits_font_and_restores", test_wm_maximize_fits_font_and_restores},
    {"wm_desktop_resize_refits_maximized", test_wm_desktop_resize_refits_maximized},
    {"wm_double_click_title_default_size", test_wm_double_click_title_default_size},
    {"wm_default_size_stays_above_taskbar", test_wm_default_size_stays_above_taskbar},
    {"wm_open_cascades_and_focuses", test_wm_open_cascades_and_focuses},
    {"wm_open_wraps_at_edge", test_wm_open_wraps_at_edge},
    {"wm_hit_front_window_wins", test_wm_hit_front_window_wins},
    {"wm_click_raises", test_wm_click_raises},
    {"wm_drag_moves_and_stays_on_desktop", test_wm_drag_moves_and_stays_on_desktop},
    {"wm_taskbar", test_wm_taskbar},
    {"wm_close", test_wm_close},
    {"wm_full_and_bad_args", test_wm_full_and_bad_args},
    {"wm_long_title_is_cut", test_wm_long_title_is_cut},
    {"wm_set_resizable_bad_args", test_wm_set_resizable_bad_args},
    {"wm_resize_hit", test_wm_resize_hit},
    {"wm_resize_drag", test_wm_resize_drag},
    {"wm_resize_drag_at_scale_2", test_wm_resize_drag_at_scale_2},
    {"wm_resize_drag_ends", test_wm_resize_drag_ends},
    {"wm_resizable_double_click_opening_size", test_wm_resizable_double_click_opening_size},
    {"wm_resizable_maximize", test_wm_resizable_maximize},
    {"wm_set_resizable_while_maximized", test_wm_set_resizable_while_maximized},
    {"wm_move_resize", test_wm_move_resize},
    {"wm_place", test_wm_place},
    {"wm_scale_drag", test_wm_scale_drag},
    {"wm_hidden", test_wm_hidden},
    {"wm_hidden_stops_drag", test_wm_hidden_stops_drag},
    {"wm_set_title", test_wm_set_title},
    {"wm_sessions", test_wm_sessions},
    {NULL, NULL},
};
