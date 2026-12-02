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
    return sx_wm_open(&g_wm, title, SX_CONTENT_TERMINAL, &dummy, 640, 200, 2.0f);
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
    CHECK(sx_wm_open(&g_wm, NULL, SX_CONTENT_TERMINAL, NULL, 10, 10, 1.0f) == -1);
    sx_wm_init(&g_wm, 1600, 1000);
    CHECK(sx_wm_open(&g_wm, "Z", SX_CONTENT_TERMINAL, NULL, 0, 10, 1.0f) == -1);
    CHECK(sx_wm_open(&g_wm, "Z", SX_CONTENT_TERMINAL, NULL, 10, 10, 0.0f) == -1);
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
    sx_wm_set_menu(&g_wm, items, 2);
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

/* A box that is turned off has no width and its place is title bar. */
static void test_wm_boxes(void)
{
    sx_wm_init(&g_wm, 1000, 600);
    const int id = sx_wm_open(&g_wm, "p", SX_CONTENT_PROGRAM, NULL, 300, 100, 1.0f);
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

const TestCase wm_tests[] = {
    {"wm_boxes", test_wm_boxes},
    {"wm_start_menu", test_wm_start_menu},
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
    {NULL, NULL},
};
