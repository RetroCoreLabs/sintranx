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
        sx_win_close_box(w, (uint32_t)(uintptr_t)win->content);
        if (!was_asked(asked, asked->count, owner))
        {
            asked->numbers[asked->count++] = owner;
        }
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
