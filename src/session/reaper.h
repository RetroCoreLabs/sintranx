/*
 * reaper.h - ends things that may take long to end, so that no other thread waits for them.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md section 3. The desktop's thread hands over a terminal it has closed;
 * its join, its SINTRAN session's end and its memory are done here. Each has a thread of its
 * own, so one that never ends does not keep the others.
 */
#ifndef SX_REAPER_H
#define SX_REAPER_H

#include <stddef.h>
#include <stdint.h>

typedef struct SxReaper SxReaper;

/** @brief A reaper, or NULL (out of memory, no lock). */
SxReaper *sx_reaper_create(void);

/** @brief Wait until all has ended, and free it. NULL does nothing. */
void sx_reaper_destroy(SxReaper *r);

/**
 * @brief Run fn(arg) on a thread of its own. When there is no thread to be had, it is run here.
 * @param r The reaper.
 * @param fn Ends and frees arg.
 * @param arg The thing.
 */
void sx_reaper_add(SxReaper *r, void (*fn)(void *arg), void *arg);

/**
 * @brief Wait until all that was handed over has ended.
 * @param r The reaper.
 * @param timeout_ms How long at most; below 0: without end.
 * @return How many have not ended.
 */
size_t sx_reaper_wait(SxReaper *r, int32_t timeout_ms);

#endif /* SX_REAPER_H */
