/*
 * core.h - the one SINTRAN core of sintranx: ndmonlib's MonSystem, started and stopped on the
 * kernel thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-01 (src/docs/os-design.md): one ndmonlib and one SINTRAN core,
 * shared by nd100x and nd500x programs, every console and every user; the file system lives
 * in it. ndmonlib keeps that core in one process-wide record (mon_system(), mon_session.h);
 * this module makes sure only the kernel thread ever starts, uses or stops it.
 */
#ifndef SX_CORE_H
#define SX_CORE_H

#include "kernel.h"

/**
 * @brief Start the core on the kernel thread: set the SINTRAN root folder, then mon_init().
 * @param k    The kernel thread.
 * @param root The host folder that holds the SINTRAN files; NULL for ndmonlib's default
 *             (the current folder).
 * @return 0, or -1 when the kernel refused the call or the core is started already.
 */
int sx_core_start(SxKernel *k, const char *root);

/**
 * @brief Stop the core on the kernel thread (mon_shutdown()).
 * @param k The kernel thread.
 * @return 0, or -1 when the kernel refused the call or the core is not started.
 */
int sx_core_stop(SxKernel *k);

#endif
