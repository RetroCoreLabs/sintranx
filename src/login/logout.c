/*
 * logout.c - a log-out and the programs of its session (see logout.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "logout.h"

#include <stdio.h>
#include <string.h>

#define LOGOUT_PROGRAMS_MAX 128u

static bool was_asked(const SxLogoutAsked *asked, size_t count, uint32_t number)
{
    for (size_t i = 0; i < count; i++)
    {
        if (asked->numbers[i] == number)
        {
            return true;
        }
    }
    return false;
}

void sx_logout_ask(const SxWm *wm, SxWinService *w, uint32_t session, SxLogoutAsked *asked)
{
    const size_t before = asked->count; /* a program may have several windows */
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind != SX_CONTENT_PROGRAM || win->session != session || win->no_close)
        {
            continue;
        }
        const uint32_t owner = sx_win_owner(w, (uint32_t)(uintptr_t)win->content);
        if (owner == 0 || was_asked(asked, before, owner) || asked->count >= SX_LOGOUT_ASKED_MAX)
        {
            continue;
        }
        (void)sx_win_take_refused(w, owner); /* a no from before this log-out does not count */
        sx_win_close_box(w, (uint32_t)(uintptr_t)win->content);
        if (!was_asked(asked, asked->count, owner))
        {
            asked->numbers[asked->count++] = owner;
        }
    }
}

uint64_t sx_logout_due(uint64_t due, uint64_t now, bool box_open)
{
    const uint64_t later = now + SX_LOGOUT_ANSWER_MS;
    return (box_open && later > due) ? later : due;
}

SxAskStep sx_ask_step(uint64_t *due, const SxAskSeen *seen)
{
    if (due == NULL || seen == NULL)
    {
        return SX_ASK_WAIT;
    }
    *due = sx_logout_due(*due, seen->now, seen->box_open);
    /* SX_QUESTION_ (notice.h): above 0 the first button, below 0 Cancel */
    if (seen->left == 0 || seen->answer > 0)
    {
        return SX_ASK_GO;
    }
    if (seen->answer < 0 || seen->refused)
    {
        return SX_ASK_CANCEL;
    }
    if (!seen->shown && !seen->box_open && seen->now >= *due)
    {
        return SX_ASK_SHOW;
    }
    return SX_ASK_WAIT;
}

bool sx_logout_box_open(const SxWm *wm, uint32_t session)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_PROGRAM && win->session == session && win->question)
        {
            return true;
        }
    }
    return false;
}

bool sx_logout_refused(SxWinService *w, const SxLogoutAsked *asked)
{
    bool refused = false;
    for (size_t i = 0; i < asked->count; i++)
    {
        refused = sx_win_take_refused(w, asked->numbers[i]) || refused;
    }
    return refused;
}

/* Whether a program shows a question box. */
static bool asks(const SxWm *wm, SxWinService *w, uint32_t owner)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_PROGRAM && win->question &&
            sx_win_owner(w, (uint32_t)(uintptr_t)win->content) == owner)
        {
            return true;
        }
    }
    return false;
}

void sx_logout_unlock(SxWm *wm, SxWinService *w, uint32_t session, uint32_t system)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        SxWindow *win = &wm->windows[i];
        if (win->kind != SX_CONTENT_PROGRAM)
        {
            continue;
        }
        const uint32_t owner = sx_win_owner(w, (uint32_t)(uintptr_t)win->content);
        const bool mine = (win->session == session) && owner != 0 && asks(wm, w, owner);
        win->unlocked = mine || (system != 0 && owner == system);
    }
}

/* Add a name to a list; "..." once it does not fit. */
static void add_name(char *names, size_t size, const char *name)
{
    const size_t n = strlen(names);
    if (n >= 3 && strcmp(&names[n - 3], "...") == 0)
    {
        return;
    }
    const char *between = (n > 0) ? ", " : "";
    if (n + strlen(between) + strlen(name) + sizeof ", ..." <= size)
    {
        (void)snprintf(names + n, size - n, "%s%s", between, name);
    }
    else if (n + sizeof ", ..." <= size)
    {
        (void)snprintf(names + n, size - n, "%s...", between);
    }
}

size_t sx_logout_left(SxSubsystems *ss, SxProcTable *t, uint32_t session, uint32_t except,
                      char *names, size_t size)
{
    uint32_t list[LOGOUT_PROGRAMS_MAX];
    size_t n = sx_procs_of(t, session, list, LOGOUT_PROGRAMS_MAX);
    size_t left = (n > LOGOUT_PROGRAMS_MAX) ? n - LOGOUT_PROGRAMS_MAX : 0;
    n = (n > LOGOUT_PROGRAMS_MAX) ? LOGOUT_PROGRAMS_MAX : n;
    names[0] = '\0';
    for (size_t i = 0; i < n; i++)
    {
        const SxProgram *p = sx_program_look(ss, list[i], NULL);
        SxProcInfo info;
        if (list[i] == except || (p != NULL && p->on_desktop) ||
            sx_proc_info(t, list[i], &info) != 0)
        {
            continue;
        }
        add_name(names, size, info.name);
        left++;
    }
    return left;
}

void sx_logout_stop(SxSubsystems *ss, SxProcTable *t, uint32_t session)
{
    uint32_t list[LOGOUT_PROGRAMS_MAX];
    size_t n = sx_procs_of(t, session, list, LOGOUT_PROGRAMS_MAX);
    n = (n > LOGOUT_PROGRAMS_MAX) ? LOGOUT_PROGRAMS_MAX : n;
    for (size_t i = 0; i < n; i++)
    {
        (void)sx_program_stop(ss, list[i]); /* -1: it has ended meanwhile */
    }
}

/* ---- shutdown ---- */

void sx_shutdown_ask(const SxWm *wm, SxWinService *w, SxLogins *logins, SxLogoutAsked *asked)
{
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(logins, list, SX_LOGINS_MAX);
    for (size_t i = 0; i < n; i++)
    {
        if (list[i].kind == SX_LOGIN_DESKTOP && list[i].state != SX_LOGIN_ENDING)
        {
            sx_logout_ask(wm, w, list[i].number, asked);
        }
    }
}

size_t sx_shutdown_left(SxSubsystems *ss, SxProcTable *t, SxLogins *logins, uint32_t shown,
                        uint32_t except, char *names, size_t size)
{
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(logins, list, SX_LOGINS_MAX);
    size_t left = sx_logout_left(ss, t, shown, except, names, size);
    for (size_t i = 0; i < n; i++)
    {
        char other[64]; /* the names in it are not shown */
        char what[SX_LOGIN_USER_MAX + 32] = "";
        if (list[i].number == shown || list[i].state == SX_LOGIN_ENDING)
        {
            continue;
        }
        if (list[i].kind != SX_LOGIN_DESKTOP)
        {
            (void)snprintf(what, sizeof what, "%s over %s", list[i].user,
                           (list[i].kind == SX_LOGIN_SSH) ? "ssh" : "telnet");
        }
        else if (sx_logout_left(ss, t, list[i].number, 0, other, sizeof other) > 0)
        {
            (void)snprintf(what, sizeof what, "locked session of %s", list[i].user);
        }
        if (what[0] != '\0')
        {
            add_name(names, size, what);
            left++;
        }
    }
    return left;
}

size_t sx_shutdown_stop_system(SxSubsystems *ss, SxProcTable *t, uint64_t now, uint64_t *asked_at)
{
    uint32_t list[LOGOUT_PROGRAMS_MAX];
    size_t n = sx_procs_system(t, list, LOGOUT_PROGRAMS_MAX);
    const size_t have = (n > LOGOUT_PROGRAMS_MAX) ? LOGOUT_PROGRAMS_MAX : n;
    bool ending = false;
    for (size_t i = 0; i < have; i++)
    {
        if (sx_program_stopping(ss, list[i]))
        {
            ending = true;
            continue;
        }
        if (!ending || now - *asked_at >= SX_SHUTDOWN_NEXT_MS)
        {
            *asked_at = now;
            (void)sx_program_stop(ss, list[i]); /* -1: it has ended meanwhile */
        }
        break;
    }
    return n;
}
