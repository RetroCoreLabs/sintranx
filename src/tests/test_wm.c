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

static int open_one(const char *title)
{
    static int dummy;
    return sx_wm_open(&g_wm, title, SX_CONTENT_TERMINAL, &dummy, 640, 384);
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
    CHECK(wa->frame.w == 640 + (2 * SX_WM_BORDER));
    CHECK(wa->frame.h == 384 + SX_WM_TITLE_H + (2 * SX_WM_BORDER));
    CHECK(sx_wm_focused(&g_wm)->id == b); /* the newest is in front */
}

static void test_wm_open_wraps_at_edge(void)
{
    sx_wm_init(&g_wm, 680, 480); /* a 644-wide frame fits at x 20, not at x 50 */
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
    SxRect close = sx_wm_close_rect(sx_wm_find(&g_wm, b));
    h = sx_wm_hit(&g_wm, close.x + 1, close.y + 1);
    CHECK(h.kind == SX_HIT_CLOSE && h.window_id == b);
    h = sx_wm_hit(&g_wm, 1500, 900);
    CHECK(h.kind == SX_HIT_DESKTOP && h.window_id == -1);
}

static void test_wm_click_raises(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    (void)open_one("B");
    SxHit h = sx_wm_mouse_down(&g_wm, 25, 30); /* A's title bar */
    sx_wm_mouse_up(&g_wm);
    CHECK(h.window_id == a);
    CHECK(sx_wm_focused(&g_wm)->id == a);
}

static void test_wm_drag_moves_and_stays_on_desktop(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A");
    (void)sx_wm_mouse_down(&g_wm, 30, 25); /* 10, 5 inside the frame */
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
    CHECK(h.kind == SX_HIT_NEW_TERMINAL);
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
    CHECK(sx_wm_open(&g_wm, NULL, SX_CONTENT_TERMINAL, NULL, 10, 10) == -1);
    sx_wm_init(&g_wm, 1600, 1000);
    CHECK(sx_wm_open(&g_wm, "Z", SX_CONTENT_TERMINAL, NULL, 0, 10) == -1);
}

static void test_wm_long_title_is_cut(void)
{
    sx_wm_init(&g_wm, 1600, 1000);
    int a = open_one("A title that is much longer than thirty-two characters");
    CHECK(strlen(sx_wm_find(&g_wm, a)->title) == SX_WM_TITLE_MAX);
}

const TestCase wm_tests[] = {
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
