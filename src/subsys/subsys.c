/*
 * subsys.c - the registry of the subsystems (see subsys.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "subsys.h"

#include <stdio.h>

#include <SDL3/SDL.h>

typedef struct
{
    const SxSubsystem *sub;
    void *state;
} Entry;

struct SxSubsystems
{
    SxKernel *kernel;
    Entry entries[SX_SUBSYSTEMS_MAX];
    size_t count;
};

SxSubsystems *sx_subsystems_create(SxKernel *k)
{
    SxSubsystems *ss = SDL_calloc(1, sizeof *ss);
    if (ss != NULL)
    {
        ss->kernel = k;
    }
    return ss;
}

void sx_subsystems_destroy(SxSubsystems *ss)
{
    if (ss == NULL)
    {
        return;
    }
    for (size_t i = ss->count; i > 0; i--)
    {
        ss->entries[i - 1].sub->take_down(ss->entries[i - 1].state);
    }
    SDL_free(ss);
}

int sx_subsystems_add(SxSubsystems *ss, const SxSubsystem *sub, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (ss == NULL || sub == NULL || ss->count >= SX_SUBSYSTEMS_MAX)
    {
        (void)snprintf(why, whyn, "bad subsystem, or no room for one more");
        return -1;
    }
    void *state = sub->bring_up(ss->kernel, why, whyn);
    if (state == NULL)
    {
        return -1;
    }
    ss->entries[ss->count].sub = sub;
    ss->entries[ss->count].state = state;
    ss->count++;
    return 0;
}

const SxSubsystem *sx_subsystems_for(const SxSubsystems *ss, const char *path, void **state)
{
    if (ss == NULL || path == NULL)
    {
        return NULL;
    }
    const Entry *best = NULL;
    SxClaim claim = SX_CLAIM_NO;
    for (size_t i = 0; i < ss->count; i++)
    {
        const SxClaim c = ss->entries[i].sub->claims(path);
        if (c > claim)
        {
            claim = c;
            best = &ss->entries[i];
        }
    }
    if (best != NULL && state != NULL)
    {
        *state = best->state;
    }
    return (best != NULL) ? best->sub : NULL;
}
