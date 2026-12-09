/*
 * batch.h - SINTRAN III's batch processes in sintranx: each running batch process is a hidden
 * session with no window, which runs the jobs of its queue (APPEND-BATCH) through the same
 * command line and program paths as a terminal. The queue, the @ENTER log-in, the heading and the
 * end of a job are ndmonlib's (mon_batch.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_BATCH_H
#define SX_BATCH_H

#include "run.h"

/**
 * @brief Make the runner's batch processes work: from now on a job appended to a running batch
 *        process (APPEND-BATCH, also as an initial command) is run by that process's own hidden
 *        session, on a thread of its own. Call once, before the initial commands.
 * @param r The runner; it must outlive sx_batch_stop.
 * @return 0; -1 when r is NULL or the kernel thread did not take the call.
 */
int sx_batch_start(SxRunner *r);

/**
 * @brief Stop the batch sessions: a job running ends after its current line, the threads end
 *        and the sessions are given back. Before the runner is destroyed.
 */
void sx_batch_stop(void);

/**
 * @brief Wait until no batch job runs or waits (the tests, and the start-up before the first
 *        log-in in headless runs).
 * @param timeout_ms At most this long.
 * @return 0 when idle; -1 on the timeout.
 */
int sx_batch_wait_idle(unsigned timeout_ms);

#endif
