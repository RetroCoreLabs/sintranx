/*
 * ssh_guard.c - limits and delays of the ssh server (see ssh_guard.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "ssh_guard.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#define TRIES_MAX 256 /* addresses and users remembered; the one tried longest ago goes first */
#define NAME_MAX_ 64

typedef struct
{
    char kind; /* 'a' address, 'u' user; 0: free */
    char name[NAME_MAX_];
    uint32_t count;
    uint64_t last_ms;
} Tries;

struct SxSshGuard
{
    SDL_Mutex *lock;
    Tries tries[TRIES_MAX];
    char waiting[SX_SSH_MAX_WAITING][NAME_MAX_]; /* the addresses waiting; "" free */
    int connections;
};

SxSshGuard *sx_ssh_guard_create(void)
{
    SxSshGuard *g = SDL_calloc(1, sizeof *g);
    if (g == NULL)
    {
        return NULL;
    }
    g->lock = SDL_CreateMutex();
    if (g->lock == NULL)
    {
        SDL_free(g);
        return NULL;
    }
    return g;
}

void sx_ssh_guard_destroy(SxSshGuard *g)
{
    if (g == NULL)
    {
        return;
    }
    SDL_DestroyMutex(g->lock);
    SDL_free(g);
}

int sx_ssh_guard_connect(SxSshGuard *g, const char *addr)
{
    if (g == NULL || addr == NULL)
    {
        return -1;
    }
    int rc = -1;
    int slot = -1;
    int same = 0;
    SDL_LockMutex(g->lock);
    for (int i = 0; i < SX_SSH_MAX_WAITING; i++)
    {
        if (g->waiting[i][0] == '\0')
        {
            slot = i;
        }
        else if (strncmp(g->waiting[i], addr, NAME_MAX_ - 1) == 0)
        {
            same++;
        }
    }
    if (slot >= 0 && same < SX_SSH_MAX_WAITING_ONE && g->connections < SX_SSH_MAX_CONNECTIONS)
    {
        (void)snprintf(g->waiting[slot], NAME_MAX_, "%s", (addr[0] != '\0') ? addr : "?");
        g->connections++;
        rc = 0;
    }
    SDL_UnlockMutex(g->lock);
    return rc;
}

/* Take one waiting connection of addr off the list. Caller holds the lock. */
static void not_waiting(SxSshGuard *g, const char *addr)
{
    for (int i = 0; i < SX_SSH_MAX_WAITING; i++)
    {
        if (strncmp(g->waiting[i], (addr[0] != '\0') ? addr : "?", NAME_MAX_ - 1) == 0)
        {
            g->waiting[i][0] = '\0';
            return;
        }
    }
}

/* The entry of a name; NULL none. Caller holds the lock. */
static Tries *find(SxSshGuard *g, char kind, const char *name)
{
    for (int i = 0; i < TRIES_MAX; i++)
    {
        if (g->tries[i].kind == kind && strncasecmp(g->tries[i].name, name, NAME_MAX_ - 1) == 0)
        {
            return &g->tries[i];
        }
    }
    return NULL;
}

/* Count a try of a name; returns the tries before it. Caller holds the lock. */
static uint32_t count_try(SxSshGuard *g, char kind, const char *name, uint64_t now_ms)
{
    Tries *t = find(g, kind, name);
    if (t == NULL)
    {
        t = &g->tries[0];
        for (int i = 0; i < TRIES_MAX; i++)
        {
            if (g->tries[i].kind == 0)
            {
                t = &g->tries[i];
                break;
            }
            if (g->tries[i].last_ms < t->last_ms)
            {
                t = &g->tries[i];
            }
        }
        memset(t, 0, sizeof *t);
        t->kind = kind;
        (void)snprintf(t->name, sizeof t->name, "%s", name);
    }
    else if (now_ms - t->last_ms >= SX_SSH_FORGET_MS)
    {
        t->count = 0;
    }
    t->last_ms = now_ms;
    const uint32_t before = t->count;
    if (t->count < UINT32_MAX)
    {
        t->count++;
    }
    return before;
}

uint32_t sx_ssh_guard_try(SxSshGuard *g, const char *addr, const char *user, uint64_t now_ms)
{
    if (g == NULL || addr == NULL || user == NULL)
    {
        return SX_SSH_DELAY_MAX_MS;
    }
    SDL_LockMutex(g->lock);
    const uint32_t a = count_try(g, 'a', addr, now_ms);
    const uint32_t u = count_try(g, 'u', user, now_ms);
    SDL_UnlockMutex(g->lock);
    const uint32_t n = (a > u) ? a : u;
    return (n >= SX_SSH_DELAY_MAX_MS / 1000u) ? SX_SSH_DELAY_MAX_MS : n * 1000u;
}

void sx_ssh_guard_logged_in(SxSshGuard *g, const char *addr, const char *user)
{
    if (g == NULL || addr == NULL || user == NULL)
    {
        return;
    }
    SDL_LockMutex(g->lock);
    not_waiting(g, addr);
    Tries *t = find(g, 'a', addr);
    if (t != NULL)
    {
        t->kind = 0;
    }
    t = find(g, 'u', user);
    if (t != NULL)
    {
        t->kind = 0;
    }
    SDL_UnlockMutex(g->lock);
}

void sx_ssh_guard_leave(SxSshGuard *g, const char *addr, int waiting)
{
    if (g == NULL || addr == NULL)
    {
        return;
    }
    SDL_LockMutex(g->lock);
    if (waiting != 0)
    {
        not_waiting(g, addr);
    }
    g->connections--;
    SDL_UnlockMutex(g->lock);
}
