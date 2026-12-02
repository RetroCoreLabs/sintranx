/*
 * mon175.h - MON 175B from ND-100 and ND-500 programs: the window call (win/wincall.h) as
 * ndmonlib calls it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The call: an ND-100 program has the block's word address in A, an ND-500 program gives it as
 * argument 1 of a CALLG to segment 31, offset 175B (src/docs/window-call-design.md section 2).
 * The handlers run on the kernel thread; a wait is made by the run library on the program's
 * thread (ndmonlib mon_wait.h), so no other program waits for it.
 */
#ifndef SX_MON175_H
#define SX_MON175_H

#include <stdbool.h>
#include <stdint.h>

#include "subsys.h"
#include "wincall.h"

struct MonSession;

/** The program a session runs now, as the window call knows it. */
typedef struct
{
    SxWinService *w;
    uint32_t owner;         /* its number (proc.h) */
    const SxSubsystem *sub; /* its subsystem: how its memory is reached */
    bool line; /* its terminal is a network line: there is no desktop to open a window on */
    volatile int *stop; /* not 0: the run is being ended, its wait is not to be made again */
} SxMon175Caller;

/**
 * @brief Give ndmonlib both handlers. On the kernel thread, after mon_init, before the first
 *        program runs.
 * @param find The program a session runs now; NULL when it runs none. Called on the kernel
 *             thread; what it returns stays until the program's run has ended.
 * @return 0; -1 ndmonlib refused.
 */
int sx_mon175_install(const SxMon175Caller *(*find)(const struct MonSession *session));

#endif /* SX_MON175_H */
