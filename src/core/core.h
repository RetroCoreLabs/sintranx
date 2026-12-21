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

#include <stddef.h>

/** The environment variable that names a root no run may use (BUGS S31). ctest sets it to the
 *  make-run root (build/root) for every test, so a test can never use or change it. */
#define SX_FORBIDDEN_ROOT_ENV "SX_FORBIDDEN_ROOT"

/**
 * @brief Is this root the one SX_FORBIDDEN_ROOT names? Both are compared as real folders (".",
 *        "..", links and a trailing slash do not hide it; NULL is the current folder).
 * @param root     The root a run is about to use; NULL for the current folder.
 * @param why      Where the refusal text goes ("refused root <folder>: ..."); may be NULL.
 * @param why_size Size of why.
 * @return 1 when the root is forbidden, 0 when it is not or nothing is forbidden.
 */
int sx_core_root_forbidden(const char *root, char *why, size_t why_size);

/**
 * @brief Start the core on the kernel thread: set the SINTRAN root folder, then mon_init().
 * @param k    The kernel thread.
 * @param root The host folder that holds the SINTRAN files; NULL for ndmonlib's default
 *             (the current folder).
 * @return 0, or -1 when the kernel refused the call, the core is started already, or the root
 *         is forbidden (sx_core_root_forbidden; the reason goes to standard error).
 */
int sx_core_start(SxKernel *k, const char *root);

/**
 * @brief The paging system of the ND-1xx machine setting (SINTRANX/settings/ND100.json "mmu"), which the core read
 *        at its start: 1 = paging system I (MMS1, 4 page tables), 2 = paging system II (MMS2, 16 page tables).
 *        The nd100 subsystem makes its machine with it (subsys/nd100/nd100.c nd100_bring_up). ndmonlib does not
 *        hold it: no MON call answers from it (read in ndmonlib, 2026-12-21: 262B answers the CPU and the
 *        floating point only).
 * @return 1 or 2; 0 before the first core start.
 */
int sx_core_nd100_mmu(void);

/**
 * @brief Stop the core on the kernel thread (mon_shutdown()).
 * @param k The kernel thread.
 * @return 0, or -1 when the kernel refused the call or the core is not started.
 */
int sx_core_stop(SxKernel *k);

#endif
