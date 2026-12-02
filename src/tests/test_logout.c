/*
 * test_logout.c - unit tests for a log-out's programs (login/logout.h): two sessions, one logs
 * out.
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

#include "logout.h"
#include "native_programs.h"
#include "notice.h"
#include "test.h"
#include "wincalls.h"

/* A program with one window. On CLOSE it ends, or says no when its parameter is "stay". */
static SDL_AtomicInt s_refused;

static void *window_create(SxProgram *p, void *host)
{
    (void)host;
    (void)snprintf(p->name, sizeof p->name, "%.20s", p->args);
    return SDL_calloc(1, sizeof(SxCalls));
}

static void window_run(void *program, SxProgram *p)
{
    SxCalls *c = program;
    c->w = sx_procs_win(p->procs);
    c->number = p->number;
    c->mem = sx_proc_memory(p->procs, p->number, &c->memory);
    (void)sx_calls_open(c, 200, 100, 0, p->args);
    SxCallsEvent e;
    while (sx_calls_wait(c, &e))
    {
        if (e.kind == SX_WIN_EV_CLOSE && strcmp(p->args, "stay") != 0)
        {
            return;
        }
        if (e.kind == SX_WIN_EV_CLOSE)
        {
            (void)SDL_AddAtomicInt(&s_refused, 1);
        }
    }
}

typedef struct
{
    SxWinService *w;
    SxLogins *logins;
    SxTasks *tasks;
    SxProcTable *t;
    SxSubsystems *ss;
    SDL_AtomicInt answer;
    uint32_t session[2];
    SxWm wm;
} Desk;

/* What main.c's win_sync does with new windows. */
static void show_new(Desk *d)
{
    SxWinNew n;
    while (sx_win_next_new(d->w, &n))
    {
        SxProcInfo p;
        CHECK(sx_proc_info(d->t, n.owner, &p) == 0);
        const int id = sx_wm_open(&d->wm, n.title, SX_CONTENT_PROGRAM, (void *)(uintptr_t)n.handle,
                                  n.w, n.h, 1.0f, p.session);
        sx_win_set_shown(d->w, n.handle, id);
    }
    for (int id = sx_win_next_gone(d->w); id >= 0; id = sx_win_next_gone(d->w))
    {
        (void)sx_wm_close(&d->wm, id);
    }
}

#define WAIT_FOR(what)                                                                           \
    do                                                                                           \
    {                                                                                            \
        for (int tries = 0; tries < 4000 && !(what); tries++)                                    \
        {                                                                                        \
            SDL_Delay(1);                                                                        \
            show_new(&d);                                                                        \
            sx_programs_reap(d.ss, false);                                                       \
        }                                                                                        \
        CHECK(what);                                                                             \
    } while (0)

static void desk_up(Desk *d)
{
    static const SxNativeProgram ROW = {.name = "Window",
                                        .what = "test",
                                        .memory_size = SX_CALLS_MEMORY,
                                        .most = 8,
                                        .create = window_create,
                                        .run = window_run,
                                        .destroy = SDL_free};
    char why[256] = "";
    memset(d, 0, sizeof *d);
    d->w = sx_win_create();
    d->logins = sx_logins_create();
    d->tasks = sx_tasks_create(d->logins);
    d->t = sx_procs_create(d->w, d->tasks, d->logins);
    d->ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_add(d->ss, sx_native_subsystem(), why, sizeof why) == 0);
    sx_subsystems_set_procs(d->ss, d->t);
    CHECK(sx_native_add(d->ss, &ROW, NULL) == 0);
    CHECK(sx_native_add(d->ss, sx_logout_question_program(), &d->answer) == 0);
    sx_wm_init(&d->wm, 1600, 1000);
    sx_win_set_screen(d->w, 1600, 1000);
    /* The same user twice: on the desktop, and from outside. */
    d->session[0] = sx_login_start(d->logins, "GUEST", SX_LOGIN_DESKTOP, why, sizeof why);
    d->session[1] = sx_login_start(d->logins, "GUEST", SX_LOGIN_SSH, why, sizeof why);
}

static uint32_t run(Desk *d, int session, const char *name, const char *args)
{
    char why[256] = "";
    const SxProgramWhere where = {.user = "GUEST", .session = d->session[session]};
    const uint32_t n = sx_program_start(d->ss, &where, name, args, why, sizeof why);
    CHECK(n != 0);
    return n;
}

static void desk_down(Desk *d)
{
    sx_programs_reap(d->ss, true);
    sx_subsystems_destroy(d->ss);
    sx_procs_destroy(d->t);
    sx_tasks_destroy(d->tasks);
    sx_logins_destroy(d->logins);
    sx_win_destroy(d->w);
}

/* CLOSE goes to the one session's windows only. The program that says no is left and named, and
 * keeps its session; then it is ended anyway, and the other session's programs run on. */
static void test_logout_programs(void)
{
    static Desk d;
    desk_up(&d);
    SDL_SetAtomicInt(&s_refused, 0);
    (void)run(&d, 0, "Window", "goes");
    const uint32_t stay = run(&d, 0, "Window", "stay");
    const uint32_t other = run(&d, 1, "Window", "other");
    const uint32_t other_stay = run(&d, 1, "Window", "stay");
    WAIT_FOR(d.wm.count == 4);
    char names[64];
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], 0, names, sizeof names) == 2);
    CHECK(strcmp(names, "stay, goes") == 0);
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], stay, names, sizeof names) == 1);
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], 0, names, 9) == 2 && strcmp(names, "...") == 0);
    SxLogoutAsked asked = {.count = 0};
    sx_logout_ask(&d.wm, d.w, d.session[0], &asked);
    WAIT_FOR(SDL_GetAtomicInt(&s_refused) == 1 && d.wm.count == 3);
    (void)run(&d, 0, "Window", "late"); /* its window comes later: it alone is asked now */
    WAIT_FOR(d.wm.count == 4);
    sx_logout_ask(&d.wm, d.w, d.session[0], &asked);
    WAIT_FOR(d.wm.count == 3);
    CHECK(SDL_GetAtomicInt(&s_refused) == 1);
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], 0, names, sizeof names) == 1);
    CHECK(strcmp(names, "stay") == 0 && sx_login_open(d.logins, d.session[0]));
    /* Log out anyway. */
    CHECK(sx_login_set_ending(d.logins, d.session[0]) == 0);
    sx_logout_stop(d.ss, d.t, d.session[0]);
    SxLoginInfo info;
    WAIT_FOR(sx_login_info(d.logins, d.session[0], &info) == 0 && info.held == 0);
    CHECK(sx_login_end(d.logins, d.session[0]) == 0);
    CHECK(sx_program_running(d.ss, other) && sx_program_running(d.ss, other_stay));
    CHECK(SDL_GetAtomicInt(&s_refused) == 1);
    CHECK(sx_logout_left(d.ss, d.t, d.session[1], 0, names, sizeof names) == 2);
    desk_down(&d);
}

/* The question box: Cancel by its close box, and no answer when it is stopped. */
static void test_logout_question(void)
{
    static Desk d;
    desk_up(&d);
    uint32_t box = run(&d, 0, "Log-out question", "Still running: EDIT.");
    WAIT_FOR(d.wm.count == 1);
    char names[64];
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], box, names, sizeof names) == 0);
    CHECK(SDL_GetAtomicInt(&d.answer) == SX_QUESTION_OPEN);
    SxLogoutAsked asked = {.count = 0};
    sx_logout_ask(&d.wm, d.w, d.session[0], &asked);
    WAIT_FOR(SDL_GetAtomicInt(&d.answer) == SX_QUESTION_CANCEL && d.wm.count == 0);
    SDL_SetAtomicInt(&d.answer, SX_QUESTION_OPEN);
    box = run(&d, 0, "Log-out question", "Still running: EDIT.");
    WAIT_FOR(d.wm.count == 1);
    CHECK(sx_program_stop(d.ss, box) == 0);
    WAIT_FOR(d.wm.count == 0);
    CHECK(SDL_GetAtomicInt(&d.answer) == SX_QUESTION_OPEN);
    desk_down(&d);
}

const TestCase logout_tests[] = {
    {"logout_programs", test_logout_programs},
    {"logout_question", test_logout_question},
    {NULL, NULL},
};
