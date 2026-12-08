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
    const uint32_t main = sx_calls_open(c, 200, 100, 0, p->args);
    const bool says_no = strcmp(p->args, "stay") == 0 || strcmp(p->args, "cancel") == 0;
    if (strcmp(p->args, "box") == 0)
    {
        (void)sx_calls_open(c, 100, 50, SX_WIN_FLAG_QUESTION, "box: a question");
    }
    SxCallsEvent e;
    while (sx_calls_wait(c, &e))
    {
        if (e.kind == SX_WIN_EV_CLOSE && !says_no)
        {
            return;
        }
        if (e.kind == SX_WIN_EV_CLOSE)
        {
            (void)SDL_AddAtomicInt(&s_refused, 1);
        }
        if (e.kind == SX_WIN_EV_CLOSE && strcmp(p->args, "cancel") == 0)
        {
            sx_calls_refuse_close(c, main); /* as Cancel in its own question */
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
        int owner = 0;
        for (size_t i = 0; i < d->wm.count && owner == 0; i++)
        {
            const SxWindow *win = &d->wm.windows[i];
            const bool same = sx_win_owner(d->w, (uint32_t)(uintptr_t)win->content) == n.owner;
            owner = (same && win->id != id && !win->question) ? win->id : 0;
        }
        if ((n.flags & (SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM)) != 0)
        {
            CHECK(sx_wm_set_box(&d->wm, id, owner, (n.flags & SX_WIN_FLAG_SYSTEM) != 0) == 0);
        }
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
    CHECK(sx_native_add(d->ss, sx_shutdown_question_program(), &d->answer) == 0);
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

/* Draw the question as the desktop does: is there anything beside its background? A picture of it
 * is kept where SX_TEST_PICTURES says. */
static void draw_question(Desk *d, uint32_t box)
{
    const SxWindow *win = &d->wm.windows[0];
    for (size_t i = 0; i < d->wm.count; i++)
    {
        const SxWindow *one = &d->wm.windows[i];
        win = (sx_win_owner(d->w, (uint32_t)(uintptr_t)one->content) == box) ? one : win;
    }
    const SxRect rc = {0, 0, win->base_w, win->base_h};
    SDL_Surface *s = SDL_CreateSurface(rc.w, rc.h, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    CHECK(r != NULL);
    sx_win_draw(r, d->w, (uint32_t)(uintptr_t)win->content, rc);
    CHECK(SDL_RenderPresent(r));
    const Uint32 *pixels = s->pixels;
    bool drawn = false;
    for (size_t i = 1; i < (size_t)s->pitch / 4u * (size_t)rc.h; i++)
    {
        drawn = drawn || pixels[i] != pixels[0];
    }
    CHECK(drawn);
    const char *folder = SDL_getenv("SX_TEST_PICTURES");
    if (folder != NULL)
    {
        char path[512];
        (void)snprintf(path, sizeof path, "%s/shutdown_question.bmp", folder);
        CHECK(SDL_SaveBMP(s, path));
    }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
}

/* A shutdown: what it has to ask about, with a locked session and a remote user; the locked
 * session's program is asked too, the remote user's is not. */
static void test_shutdown_left(void)
{
    static Desk d;
    char why[256] = "";
    char names[128];
    desk_up(&d);
    SDL_SetAtomicInt(&s_refused, 0);
    CHECK(sx_login_lock(d.logins, d.session[0]) == 0);
    const uint32_t shown = sx_login_start(d.logins, "SYSTEM", SX_LOGIN_DESKTOP, why, sizeof why);
    CHECK(sx_shutdown_left(d.ss, d.t, d.logins, shown, 0, names, sizeof names) == 1);
    CHECK(strcmp(names, "GUEST over ssh") == 0);
    (void)run(&d, 0, "Window", "stay");
    (void)run(&d, 1, "Window", "stay");
    const SxProgramWhere where = {.user = "SYSTEM", .session = shown};
    const uint32_t box = sx_program_start(d.ss, &where, "Shutdown question",
                                          "Still running: Text editor, locked session of GUEST, "
                                          "GUEST over ssh. Unsaved text is lost.",
                                          why, sizeof why);
    CHECK(box != 0);
    WAIT_FOR(d.wm.count == 3);
    WAIT_FOR(sx_win_waiting(d.w, box)); /* its elements are made */
    draw_question(&d, box);
    CHECK(sx_shutdown_left(d.ss, d.t, d.logins, shown, box, names, sizeof names) == 2);
    CHECK(strcmp(names, "locked session of GUEST, GUEST over ssh") == 0);
    CHECK(sx_shutdown_left(d.ss, d.t, d.logins, shown, 0, names, sizeof names) == 3);
    /* On the log-in page nothing is shown. */
    CHECK(sx_shutdown_left(d.ss, d.t, d.logins, 0, 0, names, sizeof names) == 3);
    SxLogoutAsked asked = {.count = 0};
    sx_shutdown_ask(&d.wm, d.w, d.logins, &asked);
    WAIT_FOR(SDL_GetAtomicInt(&s_refused) == 1);
    WAIT_FOR(SDL_GetAtomicInt(&d.answer) == SX_QUESTION_CANCEL);
    CHECK(asked.count == 2 && SDL_GetAtomicInt(&s_refused) == 1);
    /* The question is a program of the shown session and counts (except 0) until it has ended;
     * answered, it ends on its own thread. The shutdown itself passes it as except (main.c).
     * It has ended when it is reaped (sx_programs_reap -> end_program -> sx_proc_end), not when
     * its thread is finished: sx_program_running is false from the moment the thread sets
     * finished, but its record stays in the process table, and is counted, until the reap.
     * Waiting for !sx_program_running let the thread finish between WAIT_FOR's reap and its
     * check, and the last check below then counted the question (seen under valgrind,
     * test_logout.c:298; test_finished_not_ended shows the two states). */
    SxProcInfo box_info;
    WAIT_FOR(sx_proc_info(d.t, box, &box_info) != 0);
    /* Sessions that are ending are not asked about. */
    CHECK(sx_login_set_ending(d.logins, d.session[0]) == 0);
    CHECK(sx_login_set_ending(d.logins, d.session[1]) == 0);
    CHECK(sx_shutdown_left(d.ss, d.t, d.logins, shown, 0, names, sizeof names) == 0);
    desk_down(&d);
}

/* A program whose thread is finished but which is not reaped yet is not running, and has not
 * ended: its record is still in the process table and a log-out or shutdown counts it. Only the
 * reap (sx_programs_reap) ends it. */
static void test_finished_not_ended(void)
{
    static Desk d;
    char names[128];
    SxProcInfo info;
    desk_up(&d);
    const uint32_t n = run(&d, 0, "Window", "a");
    for (int tries = 0; tries < 4000 && d.wm.count != 1; tries++)
    {
        SDL_Delay(1);
        show_new(&d);
    }
    CHECK(d.wm.count == 1);
    CHECK(sx_program_stop(d.ss, n) == 0);
    for (int tries = 0; tries < 4000 && sx_program_running(d.ss, n); tries++)
    {
        SDL_Delay(1);
        show_new(&d); /* no reap here */
    }
    CHECK(!sx_program_running(d.ss, n));
    CHECK(sx_proc_info(d.t, n, &info) == 0);
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], 0, names, sizeof names) == 1);
    sx_programs_reap(d.ss, false);
    CHECK(sx_proc_info(d.t, n, &info) != 0);
    CHECK(sx_logout_left(d.ss, d.t, d.session[0], 0, names, sizeof names) == 0);
    desk_down(&d);
}

/* The programs of no session: the newest first, the next when it has ended, or after a time. */
static void test_shutdown_system(void)
{
    static Desk d;
    char why[256] = "";
    uint32_t list[4];
    desk_up(&d);
    const SxProgramWhere where = {.user = "SYSTEM", .session = 0};
    const uint32_t first = sx_program_start(d.ss, &where, "Window", "a", why, sizeof why);
    const uint32_t second = sx_program_start(d.ss, &where, "Window", "b", why, sizeof why);
    (void)run(&d, 0, "Window", "session");
    WAIT_FOR(d.wm.count == 3);
    CHECK(sx_procs_system(d.t, list, 4) == 2 && list[0] == second && list[1] == first);
    CHECK(sx_procs_system(NULL, list, 4) == 0);
    uint64_t asked_at = 0;
    CHECK(sx_shutdown_stop_system(d.ss, d.t, 10000, &asked_at) == 2);
    CHECK(sx_program_stopping(d.ss, second) && !sx_program_stopping(d.ss, first));
    /* It is not reaped here, so it has not ended: the next is asked only when the time is up. */
    CHECK(sx_shutdown_stop_system(d.ss, d.t, 10000 + SX_SHUTDOWN_NEXT_MS - 1, &asked_at) == 2);
    CHECK(!sx_program_stopping(d.ss, first));
    CHECK(sx_shutdown_stop_system(d.ss, d.t, 10000 + SX_SHUTDOWN_NEXT_MS, &asked_at) == 2);
    CHECK(sx_program_stopping(d.ss, first));
    WAIT_FOR(sx_shutdown_stop_system(d.ss, d.t, 20000, &asked_at) == 0);
    CHECK(sx_procs_count(d.t) == 1); /* the session's is not touched */
    desk_down(&d);
}

/* The system's question waits SX_LOGOUT_ANSWER_MS, counted again from the last moment a program's
 * own question box was open. */
static void test_logout_due(void)
{
    const uint64_t asked = 1000;
    uint64_t due = asked + SX_LOGOUT_ANSWER_MS;
    CHECK(sx_logout_due(due, asked + 10, false) == due);
    due = sx_logout_due(due, asked + 3000, true); /* a box opened */
    CHECK(due == asked + 3000 + SX_LOGOUT_ANSWER_MS);
    CHECK(sx_logout_due(due, asked + 3500, false) == due);
    CHECK(SX_LOGOUT_ANSWER_MS == 5000u);
}

/* The one rule of a log-out and a shutdown: a program's box first, the system's question only
 * SX_LOGOUT_ANSWER_MS after the programs were asked or a box was last open (the shutdown asked
 * after 0.3 seconds before), Cancel or a program's no ends it. */
static void test_ask_step(void)
{
    const uint64_t asked = 1000;
    uint64_t due = asked + SX_LOGOUT_ANSWER_MS;
    SxAskSeen seen = {.now = asked + 300, .left = 2};
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_WAIT); /* the old shutdown asked here */
    seen.now = asked + 4000;
    seen.box_open = true; /* a program's own box: no system question while it is open */
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_WAIT);
    seen.now = asked + 5000;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_WAIT);
    seen.box_open = false;
    seen.now = asked + 9999;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_WAIT);
    seen.now = asked + 10000; /* 5 seconds after the box was last seen */
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_SHOW);
    seen.shown = true;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_WAIT);
    seen.answer = SX_QUESTION_CANCEL;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_CANCEL);
    seen.answer = SX_QUESTION_OPEN;
    seen.refused = true;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_CANCEL);
    seen.refused = false;
    seen.answer = SX_QUESTION_YES;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_GO);
    seen.answer = SX_QUESTION_OPEN;
    seen.left = 0;
    CHECK(sx_ask_step(&due, &seen) == SX_ASK_GO);
    CHECK(sx_ask_step(NULL, &seen) == SX_ASK_WAIT);
}

/* Cancel in a program's own question (REFUSE-CLOSE) is seen once; a program that only stays
 * open has not answered. */
static void test_logout_cancel(void)
{
    static Desk d;
    desk_up(&d);
    SDL_SetAtomicInt(&s_refused, 0);
    (void)run(&d, 0, "Window", "stay");
    WAIT_FOR(d.wm.count == 1);
    SxLogoutAsked asked = {.count = 0};
    sx_logout_ask(&d.wm, d.w, d.session[0], &asked);
    WAIT_FOR(SDL_GetAtomicInt(&s_refused) == 1);
    CHECK(!sx_logout_refused(d.w, &asked));
    (void)run(&d, 0, "Window", "cancel");
    WAIT_FOR(d.wm.count == 2);
    sx_logout_ask(&d.wm, d.w, d.session[0], &asked);
    WAIT_FOR(SDL_GetAtomicInt(&s_refused) == 2);
    bool seen = false;
    for (int tries = 0; tries < 2000 && !seen; tries++)
    {
        SDL_Delay(1);
        seen = sx_logout_refused(d.w, &asked);
    }
    CHECK(seen && !sx_logout_refused(d.w, &asked));
    desk_down(&d);
}

/* A program's question box: it opens over its window and moves with it; the log-out sees it;
 * the locked desktop lets only it, its program's window and the system's question react. */
static void test_logout_lock(void)
{
    static Desk d;
    desk_up(&d);
    const uint32_t other = run(&d, 0, "Window", "other");
    const uint32_t asking = run(&d, 0, "Window", "box");
    WAIT_FOR(d.wm.count == 3);
    CHECK(sx_logout_box_open(&d.wm, d.session[0]) && !sx_logout_box_open(&d.wm, d.session[1]));
    SxWindow *box = NULL;
    SxWindow *mine = NULL;
    SxWindow *rest = NULL;
    for (size_t i = 0; i < d.wm.count; i++)
    {
        SxWindow *win = &d.wm.windows[i];
        const uint32_t owner = sx_win_owner(d.w, (uint32_t)(uintptr_t)win->content);
        box = win->question ? win : box;
        mine = (owner == asking && !win->question) ? win : mine;
        rest = (owner == other) ? win : rest;
    }
    CHECK(box != NULL && mine != NULL && rest != NULL && box->box_of == mine->id);
    CHECK(box->frame.x + (box->frame.w / 2) == mine->frame.x + (mine->frame.w / 2));
    const int box_id = box->id;
    const int mine_id = mine->id;
    const int rest_id = rest->id;
    const int bx = box->frame.x;
    CHECK(sx_wm_move_resize(&d.wm, mine_id, mine->frame.x + 40, mine->frame.y, mine->base_w,
                            mine->base_h) == 0);
    CHECK(sx_wm_find(&d.wm, box_id)->frame.x == bx + 40);
    sx_wm_set_locked(&d.wm, true);
    sx_logout_unlock(&d.wm, d.w, d.session[0], other); /* other plays the system's question */
    CHECK(sx_wm_find(&d.wm, box_id)->unlocked && sx_wm_find(&d.wm, mine_id)->unlocked);
    CHECK(sx_wm_find(&d.wm, rest_id)->unlocked);
    sx_logout_unlock(&d.wm, d.w, d.session[0], 0);
    CHECK(!sx_wm_find(&d.wm, rest_id)->unlocked);
    sx_wm_set_locked(&d.wm, false);
    CHECK(!sx_wm_find(&d.wm, box_id)->unlocked);
    desk_down(&d);
}

const TestCase logout_tests[] = {
    {"logout_due", test_logout_due},
    {"ask_step", test_ask_step},
    {"logout_cancel", test_logout_cancel},
    {"logout_lock", test_logout_lock},
    {"logout_programs", test_logout_programs},
    {"logout_question", test_logout_question},
    {"shutdown_left", test_shutdown_left},
    {"shutdown_system", test_shutdown_system},
    {"finished_not_ended", test_finished_not_ended},
    {NULL, NULL},
};
