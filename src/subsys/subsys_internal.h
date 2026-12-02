/*
 * subsys_internal.h - the registry's fields, for subsys.c and program.c only.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_SUBSYS_INTERNAL_H
#define SX_SUBSYS_INTERNAL_H

#include <SDL3/SDL.h>

#include "program.h"

/* A program that has not been ended. */
typedef struct Running
{
    struct Running *next;
    SxSubsystems *ss;
    SxProgram p;
    SxProgramWhere where;
    const SxSubsystem *sub;
    void *state;  /* the subsystem's */
    size_t entry; /* the subsystem's, in SxSubsystems.entries */
    SDL_Thread *thread;
    bool finished; /* the thread has nothing more to do */
    SxProgramEnd end;
    char msg[8192];
} Running;

typedef struct
{
    const SxSubsystem *sub;
    void *state;
    const Running *places[SX_PLACES_MAX]; /* who has each machine; NULL: free */
} SubsysEntry;

struct SxSubsystems
{
    SxKernel *kernel;
    SxProcTable *procs;
    SDL_Mutex *lock;        /* guards the programs, finished, and the places */
    SDL_Condition *changed; /* a place became free, or a program is to stop */
    SubsysEntry entries[SX_SUBSYSTEMS_MAX];
    size_t count;
    Running *first;
};

#endif /* SX_SUBSYS_INTERNAL_H */
