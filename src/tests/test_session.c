/*
 * test_session.c - unit tests for the log-in sessions (session/session.h) and what carries their
 * number: program records and task lines.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <string.h>

#include "proc.h"
#include "session.h"
#include "tasks.h"
#include "test.h"

static uint32_t start(SxLogins *t, const char *user, SxLoginKind kind)
{
    char why[128];
    return sx_login_start(t, user, kind, why, sizeof why);
}

static void test_session_states(void)
{
    SxLogins *t = sx_logins_create();
    CHECK(sx_login_open(t, 0) && !sx_login_open(t, 1) && sx_login_desktop(t) == 0);
    const uint32_t a = start(t, "GUEST", SX_LOGIN_DESKTOP);
    CHECK(a == 1 && sx_login_desktop(t) == a && sx_login_open(t, a));
    CHECK(start(t, "SYSTEM", SX_LOGIN_DESKTOP) == 0); /* one active desktop */
    const uint32_t s = start(t, "GUEST", SX_LOGIN_SSH); /* the same user, from outside */
    CHECK(s == 2 && sx_login_desktop(t) == a);
    CHECK(sx_login_lock(t, s) == -1 && sx_login_lock(t, a) == 0 && sx_login_lock(t, a) == -1);
    CHECK(sx_login_desktop(t) == 0 && sx_login_locked_of(t, "guest") == a);
    CHECK(sx_login_open(t, a)); /* a locked session runs on */
    CHECK(start(t, "GUEST", SX_LOGIN_DESKTOP) == 0); /* its user has one */
    const uint32_t b = start(t, "SYSTEM", SX_LOGIN_DESKTOP);
    CHECK(b == 3 && sx_login_unlock(t, a) == -1);
    CHECK(sx_login_set_ending(t, b) == 0 && sx_login_set_ending(t, b) == 0);
    CHECK(!sx_login_open(t, b) && sx_login_desktop(t) == 0);
    CHECK(sx_login_unlock(t, b) == -1 && sx_login_unlock(t, a) == 0);
    CHECK(sx_login_end(t, a) == -1); /* not ending */
    CHECK(sx_login_end(t, b) == 0 && sx_login_end(t, b) == -1);
    SxLoginInfo list[4];
    CHECK(sx_logins_list(t, list, 4) == 2 && list[0].number == a && list[1].number == s);
    CHECK(list[1].kind == SX_LOGIN_SSH && strcmp(list[1].user, "GUEST") == 0 && list[1].started > 0);
    CHECK(start(t, "SYSTEM", SX_LOGIN_SSH) == 4); /* a number is not given again */
    CHECK(start(t, "", SX_LOGIN_SSH) == 0 && start(t, NULL, SX_LOGIN_SSH) == 0);
    sx_logins_destroy(t);
}

static void test_session_places(void)
{
    SxLogins *t = sx_logins_create();
    const uint32_t a = start(t, "GUEST", SX_LOGIN_DESKTOP);
    CHECK(sx_login_take(t, a) == 0 && sx_login_take(t, a) == 0);
    CHECK(sx_login_take(t, 9) == -1 && sx_login_take(NULL, 0) == 0 && sx_login_take(NULL, 1) == -1);
    CHECK(sx_login_set_ending(t, a) == 0);
    CHECK(sx_login_take(t, a) == -1);
    sx_login_give(t, a);
    CHECK(sx_login_end(t, a) == -1); /* one place is taken */
    sx_login_give(t, a);
    CHECK(sx_login_end(t, a) == 0);
    sx_logins_destroy(t);
}

/* Programs and task lines: refused for a session that is unknown or ending, and listed by their
 * session; what runs in session 0 is in no session's list. */
static void test_session_programs(void)
{
    SxLogins *l = sx_logins_create();
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(l);
    SxProcTable *t = sx_procs_create(w, tasks, l);
    const uint32_t a = start(l, "GUEST", SX_LOGIN_DESKTOP);
    SxProcStart s = {"EDIT", "GUEST", "native program", SX_MACHINE_NATIVE, a, 0, 3};
    const uint32_t p = sx_proc_start(t, &s);
    const uint32_t q = sx_proc_start(t, &s);
    s.session = 0; /* an RT program: it has an owner, and no log-in session */
    const uint32_t rt = sx_proc_start(t, &s);
    CHECK(p != 0 && q != 0 && rt != 0);
    uint32_t list[4] = {0};
    CHECK(sx_procs_of(t, a, list, 4) == 2 && list[0] == q && list[1] == p);
    CHECK(sx_procs_of(t, a, NULL, 0) == 2 && sx_procs_of(t, 0, list, 4) == 0);
    SxProcInfo info;
    CHECK(sx_proc_info(t, p, &info) == 0 && info.session == a && info.terminal == 3);
    s.session = 77;
    CHECK(sx_proc_start(t, &s) == 0);
    CHECK(sx_tasks_add(tasks, SX_TASK_USER, "x", "", "", 77) == -1);
    CHECK(sx_tasks_add(tasks, SX_TASK_SYSTEM, "x", "", "", a) == -1);
    CHECK(sx_login_set_ending(l, a) == 0);
    s.session = a;
    CHECK(sx_proc_start(t, &s) == 0);
    CHECK(sx_tasks_add(tasks, SX_TASK_USER, "x", "", "", a) == -1);
    CHECK(sx_login_end(l, a) == -1);
    CHECK(sx_proc_end(t, p) == 0 && sx_proc_end(t, q) == 0);
    CHECK(sx_login_end(l, a) == 0);
    sx_procs_destroy(t);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
    sx_logins_destroy(l);
}

const TestCase session_tests[] = {
    {"session_states", test_session_states},
    {"session_places", test_session_places},
    {"session_programs", test_session_programs},
    {NULL, NULL},
};
