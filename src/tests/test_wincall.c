/*
 * test_wincall.c - MON 175B, the window call (win/wincall.h): functions, ownership, limits,
 * events and the desktop's side. No window is opened.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "test.h"
#include "wincall.h"
#include "windemo.h"

static int call(SxWinService *w, uint32_t owner, SxWinCall *c, SxWinFunction f, uint16_t handle,
                int x, int y, const char *text)
{
    c->function = (uint16_t)f;
    c->handle = handle;
    c->x = (int16_t)x;
    c->y = (int16_t)y;
    (void)snprintf(c->text, sizeof c->text, "%s", (text != NULL) ? text : "");
    return sx_win_call(w, owner, c);
}

static uint16_t open_win(SxWinService *w, uint32_t owner, const char *title)
{
    SxWinCall c;
    memset(&c, 0, sizeof c);
    c.w = 400;
    c.h = 200;
    return (call(w, owner, &c, SX_WIN_OPEN_WINDOW, 0, 0, 0, title) == SX_WIN_OK) ? c.handle : 0;
}

/* The first slice: open, label, button; the desktop shows it; a click on the button is a CLICK
 * event for its program; CLOSE-WINDOW removes it from the screen. */
static void test_slice(void)
{
    SxWinService *w = sx_win_create();
    CHECK(w != NULL);
    SxWinCall c;
    memset(&c, 0, sizeof c);
    const uint16_t win = open_win(w, 7, "HELLO");
    CHECK(win != 0);
    CHECK(call(w, 7, &c, SX_WIN_ADD_LABEL, win, 10, 10, "Click me") == SX_WIN_OK);
    CHECK(call(w, 7, &c, SX_WIN_ADD_BUTTON, win, 10, 60, "OK") == SX_WIN_OK);
    const uint16_t button = c.handle;

    char title[SX_WIN_TEXT_MAX];
    int ww = 0;
    int wh = 0;
    CHECK(sx_win_next_new(w, title, &ww, &wh) == win);
    CHECK(strcmp(title, "HELLO") == 0 && ww == 400 && wh == 200);
    CHECK(sx_win_next_new(w, title, &ww, &wh) == 0); /* handed out once */
    sx_win_set_shown(w, win, 5);

    c.flags = SX_WIN_POLL;
    CHECK(call(w, 7, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_NO_EVENT);
    sx_win_click(w, win, 200, 200);            /* not on the button */
    sx_win_click(w, win, 10 + 2, 60 + 2);      /* on it */
    CHECK(sx_win_wait(w, 7, 0) == SX_WIN_OK);
    CHECK(call(w, 7, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_OK);
    CHECK(c.event.kind == SX_WIN_EV_CLICK && c.event.window == win && c.event.element == button);
    CHECK(call(w, 7, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_NO_EVENT);

    sx_win_close_box(w, win);
    CHECK(call(w, 7, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_OK);
    CHECK(c.event.kind == SX_WIN_EV_CLOSE && c.event.window == win);

    CHECK(call(w, 7, &c, SX_WIN_CLOSE_WINDOW, win, 0, 0, NULL) == SX_WIN_OK);
    CHECK(sx_win_next_gone(w) == 5);
    CHECK(sx_win_next_gone(w) == -1);
    CHECK(sx_win_count(w) == 0); /* the label and the button went with it */
    CHECK(call(w, 7, &c, SX_WIN_CLOSE_WINDOW, win, 0, 0, NULL) == SX_WIN_NO_SUCH_HANDLE);
    sx_win_destroy(w);
}

/* Another program's handle is refused as if it did not exist; an old handle is never taken
 * for the new window in the same slot. */
static void test_ownership(void)
{
    SxWinService *w = sx_win_create();
    SxWinCall c;
    memset(&c, 0, sizeof c);
    const uint16_t a = open_win(w, 1, "A");
    CHECK(call(w, 2, &c, SX_WIN_ADD_LABEL, a, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(call(w, 2, &c, SX_WIN_CLOSE_WINDOW, a, 0, 0, NULL) == SX_WIN_NO_SUCH_HANDLE);
    CHECK(call(w, 1, &c, SX_WIN_CLOSE_WINDOW, a, 0, 0, NULL) == SX_WIN_OK);
    const uint16_t b = open_win(w, 1, "B"); /* the same slot */
    CHECK(b != 0 && b != a && (b & 0x1FFu) == (a & 0x1FFu));
    CHECK(call(w, 1, &c, SX_WIN_ADD_LABEL, a, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(call(w, 1, &c, SX_WIN_ADD_LABEL, b, 0, 0, "x") == SX_WIN_OK);
    CHECK(call(w, 1, &c, SX_WIN_ADD_LABEL, c.handle, 0, 0, "x") == SX_WIN_WRONG_KIND);
    CHECK(call(w, 1, &c, SX_WIN_SET_TEXT, b, 0, 0, "x") == SX_WIN_WRONG_KIND);
    sx_win_destroy(w);
}

/* Bad arguments and limits are named errors. */
static void test_limits(void)
{
    SxWinService *w = sx_win_create();
    SxWinCall c;
    memset(&c, 0, sizeof c);
    c.function = 99;
    CHECK(sx_win_call(w, 1, &c) == SX_WIN_BAD_FUNCTION && c.status == SX_WIN_BAD_FUNCTION);
    CHECK(sx_win_call(w, 0, &c) == SX_WIN_BAD_ARGUMENT); /* no owner */
    c.w = 10;
    c.h = 200;
    CHECK(call(w, 1, &c, SX_WIN_OPEN_WINDOW, 0, 0, 0, "small") == SX_WIN_BAD_ARGUMENT);
    c.w = 400;
    memset(c.text, 'A', sizeof c.text); /* no end zero */
    c.function = SX_WIN_OPEN_WINDOW;
    CHECK(sx_win_call(w, 1, &c) == SX_WIN_BAD_ARGUMENT);
    for (int i = 0; i < SX_WIN_WINDOWS_EACH; i++)
    {
        CHECK(open_win(w, 1, "W") != 0);
    }
    CHECK(open_win(w, 1, "W") == 0); /* the 17th */
    CHECK(open_win(w, 2, "W") != 0); /* another program still may */
    const uint16_t win = open_win(w, 3, "E");
    CHECK(call(w, 3, &c, SX_WIN_ADD_LABEL, win, 400, 0, "x") == SX_WIN_BAD_ARGUMENT); /* outside */
    sx_win_destroy(w);
}

/* A program that ends loses everything; its shown windows are closed on screen; a full event
 * queue drops events and says so on the next one. */
static void test_release_and_queue(void)
{
    SxWinService *w = sx_win_create();
    SxWinCall c;
    memset(&c, 0, sizeof c);
    const uint16_t a = open_win(w, 4, "A");
    (void)open_win(w, 4, "B");
    CHECK(call(w, 4, &c, SX_WIN_ADD_BUTTON, a, 0, 0, "GO") == SX_WIN_OK);
    char title[SX_WIN_TEXT_MAX];
    int ww = 0;
    int wh = 0;
    CHECK(sx_win_next_new(w, title, &ww, &wh) == a);
    sx_win_set_shown(w, a, 11);
    for (int i = 0; i < SX_WIN_QUEUE + 3; i++)
    {
        sx_win_click(w, a, 2, 2);
    }
    CHECK(call(w, 4, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_OK && c.event.lost == 1);
    CHECK(call(w, 4, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_OK && c.event.lost == 0);
    sx_win_release_owner(w, 4);
    CHECK(sx_win_count(w) == 0);
    CHECK(sx_win_next_gone(w) == 11); /* only the shown one has a desktop window to close */
    CHECK(sx_win_next_gone(w) == -1);
    sx_win_destroy(w);
}

/* A waiting program is woken by an event from another thread, or by sx_win_wake. */
typedef struct
{
    SxWinService *w;
    uint16_t win;
} ClickArg;

static int click_later(void *p)
{
    ClickArg *a = p;
    SDL_Delay(50);
    sx_win_close_box(a->w, a->win);
    return 0;
}

static int wake_later(void *p)
{
    SDL_Delay(50);
    sx_win_wake(p, 8);
    return 0;
}

static void test_wait(void)
{
    SxWinService *w = sx_win_create();
    ClickArg a = {w, open_win(w, 8, "W")};
    SDL_Thread *t = SDL_CreateThread(click_later, "click", &a);
    CHECK(sx_win_wait(w, 8, 5000) == SX_WIN_OK);
    SDL_WaitThread(t, NULL);
    SxWinCall c;
    memset(&c, 0, sizeof c);
    CHECK(call(w, 8, &c, SX_WIN_WAIT_EVENT, 0, 0, 0, NULL) == SX_WIN_OK);
    t = SDL_CreateThread(wake_later, "wake", w);
    CHECK(sx_win_wait(w, 8, 5000) == SX_WIN_WAKE);
    SDL_WaitThread(t, NULL);
    CHECK(sx_win_wait(w, 8, 10) == SX_WIN_NO_EVENT); /* time ran out */
    sx_win_destroy(w);
}

/* Wait up to two seconds for cond. */
#define WAIT_FOR(cond)                                                                         \
    do                                                                                         \
    {                                                                                          \
        const Uint64 end_ = SDL_GetTicks() + 2000;                                             \
        while (!(cond) && SDL_GetTicks() < end_)                                               \
        {                                                                                      \
            SDL_Delay(5);                                                                      \
        }                                                                                      \
    } while (0)

/* The demo program, on its thread, as the desktop sees it: its window appears, two clicks on
 * "Click me" are counted, "Close" closes the window and ends the program. */
static void test_demo(void)
{
    SxWinService *w = sx_win_create();
    SxWinDemo *d = sx_windemo_start(w, 21);
    CHECK(d != NULL);
    char title[SX_WIN_TEXT_MAX];
    int ww = 0;
    int wh = 0;
    uint16_t win = 0;
    WAIT_FOR((win = sx_win_next_new(w, title, &ww, &wh)) != 0);
    CHECK(win != 0 && ww == SX_WINDEMO_W && wh == SX_WINDEMO_H);
    WAIT_FOR(sx_win_count(w) == 4); /* the window, the label, two buttons */
    CHECK(sx_win_count(w) == 4);
    sx_win_set_shown(w, win, 3);
    sx_win_click(w, win, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2);
    sx_win_click(w, win, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2);
    WAIT_FOR(sx_windemo_clicks(d) == 2);
    CHECK(sx_windemo_clicks(d) == 2);
    sx_win_click(w, win, SX_WINDEMO_CLOSE_X + 2, SX_WINDEMO_CLOSE_Y + 2);
    WAIT_FOR(!sx_windemo_running(d));
    CHECK(!sx_windemo_running(d));
    CHECK(sx_win_next_gone(w) == 3);
    CHECK(sx_win_count(w) == 0);
    sx_windemo_stop(w, d);
    sx_win_destroy(w);
}

/* Stopping the demo while it waits ends it at once and frees all it held. */
static void test_demo_stop(void)
{
    SxWinService *w = sx_win_create();
    SxWinDemo *d = sx_windemo_start(w, 22);
    WAIT_FOR(sx_win_count(w) == 4);
    const Uint64 t0 = SDL_GetTicks();
    sx_windemo_stop(w, d);
    CHECK(SDL_GetTicks() - t0 < 900); /* woken, not the wait's 1000 ms running out */
    CHECK(sx_win_count(w) == 0);
    sx_win_destroy(w);
}

const TestCase wincall_tests[] = {
    {"win_demo", test_demo},
    {"win_demo_stop", test_demo_stop},
    {"win_slice", test_slice},
    {"win_ownership", test_ownership},
    {"win_limits", test_limits},
    {"win_release_and_queue", test_release_and_queue},
    {"win_wait", test_wait},
    {NULL, NULL},
};
