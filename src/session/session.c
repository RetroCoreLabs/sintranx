/*
 * session.c - the log-in sessions (see session.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "session.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

struct SxLogins
{
    SDL_Mutex *lock; /* guards the fields below */
    SxLoginInfo entries[SX_LOGINS_MAX]; /* in the order started; a removal closes the gap */
    size_t count;
    uint32_t next_number; /* 0: used up */
};

SxLogins *sx_logins_create(void)
{
    SxLogins *t = SDL_calloc(1, sizeof *t);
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
    t->next_number = 1;
    return t;
}

void sx_logins_destroy(SxLogins *t)
{
    if (t == NULL)
    {
        return;
    }
    SDL_DestroyMutex(t->lock);
    SDL_free(t);
}

/* The session of a number, or NULL. Caller holds the lock. */
static SxLoginInfo *find(SxLogins *t, uint32_t number)
{
    for (size_t i = 0; i < t->count; i++)
    {
        if (t->entries[i].number == number)
        {
            return &t->entries[i];
        }
    }
    return NULL;
}

/* The desktop session in a state, of a user (NULL: any). Caller holds the lock. */
static SxLoginInfo *find_desktop(SxLogins *t, SxLoginState state, const char *user)
{
    for (size_t i = 0; i < t->count; i++)
    {
        SxLoginInfo *e = &t->entries[i];
        if (e->kind == SX_LOGIN_DESKTOP && e->state == state &&
            (user == NULL || SDL_strcasecmp(e->user, user) == 0))
        {
            return e;
        }
    }
    return NULL;
}

/* Why a session cannot start; NULL when it can. Caller holds the lock. */
static const char *refusal(SxLogins *t, const char *user, SxLoginKind kind)
{
    if (t->count >= SX_LOGINS_MAX || t->next_number == 0)
    {
        return "no room for another log-in";
    }
    if (kind != SX_LOGIN_DESKTOP)
    {
        return NULL;
    }
    if (find_desktop(t, SX_LOGIN_ACTIVE, NULL) != NULL)
    {
        return "a user is logged in on the desktop";
    }
    return (find_desktop(t, SX_LOGIN_LOCKED, user) != NULL)
               ? "the user has a locked session on the desktop"
               : NULL;
}

uint32_t sx_login_start(SxLogins *t, const char *user, SxLoginKind kind, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return 0;
    }
    why[0] = '\0';
    if (t == NULL || user == NULL || user[0] == '\0' || strlen(user) >= SX_LOGIN_USER_MAX ||
        (int)kind < 0 || kind > SX_LOGIN_SSH)
    {
        (void)snprintf(why, whyn, "bad argument");
        return 0;
    }
    uint32_t number = 0;
    SDL_LockMutex(t->lock);
    const char *no = refusal(t, user, kind);
    if (no != NULL)
    {
        (void)snprintf(why, whyn, "%s", no);
    }
    else
    {
        SxLoginInfo *e = &t->entries[t->count];
        memset(e, 0, sizeof *e);
        number = t->next_number;
        t->next_number++; /* UINT32_MAX is the last: then 0 */
        e->number = number;
        (void)snprintf(e->user, sizeof e->user, "%s", user);
        e->kind = kind;
        SDL_Time now = 0;
        e->started = SDL_GetCurrentTime(&now) ? now : 0;
        t->count++;
    }
    SDL_UnlockMutex(t->lock);
    return number;
}

int sx_login_lock(SxLogins *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find_desktop(t, SX_LOGIN_ACTIVE, NULL);
    const bool ok = (e != NULL) && (e->number == number);
    if (ok)
    {
        e->state = SX_LOGIN_LOCKED;
    }
    SDL_UnlockMutex(t->lock);
    return ok ? 0 : -1;
}

int sx_login_unlock(SxLogins *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find(t, number);
    const bool ok = (e != NULL) && (e->state == SX_LOGIN_LOCKED) &&
                    (find_desktop(t, SX_LOGIN_ACTIVE, NULL) == NULL);
    if (ok)
    {
        e->state = SX_LOGIN_ACTIVE;
    }
    SDL_UnlockMutex(t->lock);
    return ok ? 0 : -1;
}

int sx_login_set_ending(SxLogins *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find(t, number);
    if (e != NULL)
    {
        e->state = SX_LOGIN_ENDING;
    }
    SDL_UnlockMutex(t->lock);
    return (e != NULL) ? 0 : -1;
}

int sx_login_end(SxLogins *t, uint32_t number)
{
    if (t == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find(t, number);
    const bool ok = (e != NULL) && (e->state == SX_LOGIN_ENDING) && (e->held == 0);
    if (ok)
    {
        const size_t at = (size_t)(e - t->entries);
        memmove(e, e + 1, (t->count - at - 1) * sizeof *e);
        t->count--;
    }
    SDL_UnlockMutex(t->lock);
    return ok ? 0 : -1;
}

/* Is a session open, and if so, take places (0 or 1) in it. */
static bool take(SxLogins *t, uint32_t number, unsigned places)
{
    if (number == 0)
    {
        return true;
    }
    if (t == NULL)
    {
        return false;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find(t, number);
    const bool ok = (e != NULL) && (e->state != SX_LOGIN_ENDING);
    if (ok)
    {
        e->held += places;
    }
    SDL_UnlockMutex(t->lock);
    return ok;
}

bool sx_login_open(SxLogins *t, uint32_t number)
{
    return take(t, number, 0);
}

int sx_login_take(SxLogins *t, uint32_t number)
{
    return take(t, number, 1) ? 0 : -1;
}

void sx_login_give(SxLogins *t, uint32_t number)
{
    if (t == NULL || number == 0)
    {
        return;
    }
    SDL_LockMutex(t->lock);
    SxLoginInfo *e = find(t, number);
    if (e != NULL && e->held > 0)
    {
        e->held--;
    }
    SDL_UnlockMutex(t->lock);
}

int sx_login_info(SxLogins *t, uint32_t number, SxLoginInfo *out)
{
    if (t == NULL || out == NULL)
    {
        return -1;
    }
    SDL_LockMutex(t->lock);
    const SxLoginInfo *e = find(t, number);
    if (e != NULL)
    {
        *out = *e;
    }
    SDL_UnlockMutex(t->lock);
    return (e != NULL) ? 0 : -1;
}

size_t sx_logins_list(SxLogins *t, SxLoginInfo *out, size_t max)
{
    if (t == NULL || out == NULL)
    {
        return 0;
    }
    SDL_LockMutex(t->lock);
    const size_t n = (t->count < max) ? t->count : max;
    memcpy(out, t->entries, n * sizeof *out);
    SDL_UnlockMutex(t->lock);
    return n;
}

/* The number of the desktop session in a state, of a user (NULL: any); 0 none. */
static uint32_t desktop_number(SxLogins *t, SxLoginState state, const char *user)
{
    if (t == NULL)
    {
        return 0;
    }
    SDL_LockMutex(t->lock);
    const SxLoginInfo *e = find_desktop(t, state, user);
    const uint32_t number = (e != NULL) ? e->number : 0;
    SDL_UnlockMutex(t->lock);
    return number;
}

uint32_t sx_login_locked_of(SxLogins *t, const char *user)
{
    return (user != NULL) ? desktop_number(t, SX_LOGIN_LOCKED, user) : 0;
}

uint32_t sx_login_desktop(SxLogins *t)
{
    return desktop_number(t, SX_LOGIN_ACTIVE, NULL);
}
