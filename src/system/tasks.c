/*
 * tasks.c - the list of everything that runs in sintranx (see tasks.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "tasks.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

typedef struct
{
    int id; /* 0 = free slot */
    SxTaskGroup group;
    uint32_t login;
    char name[SX_TASK_NAME_MAX + 1];
    char owner[SX_TASK_OWNER_MAX + 1];
    char what[SX_TASK_WHAT_MAX + 1];
} TaskEntry;

struct SxTasks
{
    SDL_Mutex *lock;
    SxLogins *logins;
    TaskEntry entries[SX_TASKS_MAX]; /* in the order added; removal closes the gap */
    size_t count;
    int next_id;
};

static const char *const GROUP_TITLES[SX_TASK_GROUPS] = {
    "User programs", "RT programs", "Services", "System parts (no user started them)"};

SxTasks *sx_tasks_create(SxLogins *logins)
{
    SxTasks *t = SDL_calloc(1, sizeof *t);
    if (t == NULL)
    {
        return NULL;
    }
    t->lock = SDL_CreateMutex();
    if (t->lock == NULL)
    {
        SDL_free(t);
        return NULL;
    }
    t->logins = logins;
    t->next_id = 1;
    return t;
}

void sx_tasks_destroy(SxTasks *t)
{
    if (t == NULL)
    {
        return;
    }
    SDL_DestroyMutex(t->lock);
    SDL_free(t);
}

int sx_tasks_add(SxTasks *t, SxTaskGroup group, const char *name, const char *owner,
                 const char *what, uint32_t login)
{
    if (t == NULL || name == NULL || owner == NULL || what == NULL || (int)group < 0 ||
        group >= SX_TASK_GROUPS || (group != SX_TASK_USER && login != 0) ||
        !sx_login_open(t->logins, login))
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    int id = -1;
    if (t->count < SX_TASKS_MAX)
    {
        TaskEntry *e = &t->entries[t->count];
        e->id = t->next_id;
        e->group = group;
        e->login = login;
        (void)snprintf(e->name, sizeof e->name, "%s", name);
        (void)snprintf(e->owner, sizeof e->owner, "%s", owner);
        (void)snprintf(e->what, sizeof e->what, "%s", what);
        t->count++;
        t->next_id++;
        id = e->id;
    }
    SDL_UnlockMutex(t->lock);
    return id;
}

/* Index of entry id, or -1. Caller holds the lock. */
static int find(const SxTasks *t, int id)
{
    for (size_t i = 0; i < t->count; i++)
    {
        if (t->entries[i].id == id)
        {
            return (int)i;
        }
    }
    return -1;
}

int sx_tasks_set_what(SxTasks *t, int id, const char *what)
{
    if (t == NULL || what == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    int i = find(t, id);
    if (i >= 0)
    {
        (void)snprintf(t->entries[i].what, sizeof t->entries[i].what, "%s", what);
    }
    SDL_UnlockMutex(t->lock);
    return (i >= 0) ? 0 : -1;
}

int sx_tasks_remove(SxTasks *t, int id)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    int i = find(t, id);
    if (i >= 0)
    {
        memmove(&t->entries[i], &t->entries[i + 1],
                (t->count - (size_t)i - 1) * sizeof t->entries[0]);
        t->count--;
    }
    SDL_UnlockMutex(t->lock);
    return (i >= 0) ? 0 : -1;
}

size_t sx_tasks_count(SxTasks *t, SxTaskGroup group)
{
    if (t == NULL || (int)group < 0 || group >= SX_TASK_GROUPS)
    {
        return 0;
    }
    SDL_LockMutex(t->lock);
    size_t n = 0;
    for (size_t i = 0; i < t->count; i++)
    {
        n += (t->entries[i].group == group) ? 1u : 0u;
    }
    SDL_UnlockMutex(t->lock);
    return n;
}

/* Put text in row r of out, blank-filled; returns r + 1, or r when out is full. */
static size_t put_row(char *out, size_t rows, size_t cols, size_t r, const char *text)
{
    if (r >= rows)
    {
        return r;
    }
    char *row = &out[r * cols];
    memset(row, ' ', cols);
    size_t n = strlen(text);
    memcpy(row, text, (n < cols) ? n : cols);
    return r + 1;
}

/* Is the entry in the list of a session and its user? The system parts are in every list. */
static bool listed(const TaskEntry *e, uint32_t login, const char *user)
{
    if (login == SX_TASKS_ALL_SESSIONS || e->group == SX_TASK_SYSTEM || e->group == SX_TASK_SERVICE)
    {
        return true;
    }
    return (e->group == SX_TASK_RT) ? (SDL_strcasecmp(e->owner, user) == 0) : (e->login == login);
}

int sx_tasks_format(SxTasks *t, uint32_t login, const char *user, char *out, size_t rows,
                    size_t cols)
{
    return sx_tasks_format_ids(t, login, user, out, NULL, rows, cols);
}

/* The id of row r (written just before) when ids is given. */
static void put_id(int *ids, size_t rows, size_t r, int id)
{
    if (ids != NULL && r < rows)
    {
        ids[r] = id;
    }
}

int sx_tasks_format_ids(SxTasks *t, uint32_t login, const char *user, char *out, int *ids,
                        size_t rows, size_t cols)
{
    if (t == NULL || user == NULL || out == NULL || rows == 0 || cols == 0)
    {
        return -1;
    }
    memset(out, ' ', rows * cols);
    if (ids != NULL)
    {
        memset(ids, 0, rows * sizeof ids[0]);
    }
    char line[SX_TASK_NAME_MAX + SX_TASK_OWNER_MAX + SX_TASK_WHAT_MAX + 8];
    size_t r = 0;
    SDL_LockMutex(t->lock);
    /* The name and owner columns as wide as their longest entry (the shown ones), so the what
     * column lines up and gets the rest of the row. */
    int name_w = 8;
    int owner_w = 6;
    for (size_t i = 0; i < t->count; i++)
    {
        if (listed(&t->entries[i], login, user))
        {
            name_w = SDL_max(name_w, (int)strlen(t->entries[i].name));
            owner_w = SDL_max(owner_w, (int)strlen(t->entries[i].owner));
        }
    }
    const size_t what_at = 2 + (size_t)name_w + 1 + (size_t)owner_w + 1;
    for (int g = 0; g < (int)SX_TASK_GROUPS; g++)
    {
        if (g > 0)
        {
            r = put_row(out, rows, cols, r, "");
        }
        r = put_row(out, rows, cols, r, GROUP_TITLES[g]);
        bool any = false;
        for (size_t i = 0; i < t->count; i++)
        {
            const TaskEntry *e = &t->entries[i];
            if ((int)e->group != g || !listed(e, login, user))
            {
                continue;
            }
            any = true;
            /* A what longer than the rest of the row goes on in more rows under its column,
             * broken at a space where there is one. */
            const char *what = e->what;
            bool first = true;
            do
            {
                size_t n = strlen(what);
                const size_t room = (cols > what_at + 1) ? cols - what_at : 1;
                if (n > room)
                {
                    size_t brk = room;
                    while (brk > 0 && what[brk] != ' ')
                    {
                        brk--;
                    }
                    n = (brk > 0) ? brk : room;
                }
                (void)snprintf(line, sizeof line, "  %-*s %-*s %.*s", name_w,
                               first ? e->name : "", owner_w, first ? e->owner : "", (int)n,
                               what);
                put_id(ids, rows, r, e->id);
                r = put_row(out, rows, cols, r, line);
                what += n;
                while (*what == ' ')
                {
                    what++;
                }
                first = false;
            } while (*what != '\0');
        }
        if (!any)
        {
            r = put_row(out, rows, cols, r, "  (none)");
        }
    }
    SDL_UnlockMutex(t->lock);
    return (int)r;
}

size_t sx_tasks_copy(SxTasks *t, SxTaskInfo *out, size_t max)
{
    if (t == NULL || out == NULL)
    {
        return 0;
    }
    SDL_LockMutex(t->lock);
    size_t n = 0;
    for (size_t i = 0; i < t->count && n < max; i++)
    {
        const TaskEntry *e = &t->entries[i];
        SxTaskInfo *o = &out[n++];
        o->id = e->id;
        o->group = e->group;
        o->login = e->login;
        (void)memcpy(o->name, e->name, sizeof o->name);
        (void)memcpy(o->owner, e->owner, sizeof o->owner);
        (void)memcpy(o->what, e->what, sizeof o->what);
    }
    SDL_UnlockMutex(t->lock);
    return n;
}

const char *sx_tasks_group_title(SxTaskGroup group)
{
    return ((int)group >= 0 && group < SX_TASK_GROUPS) ? GROUP_TITLES[group] : "";
}
