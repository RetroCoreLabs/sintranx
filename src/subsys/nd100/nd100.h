/*
 * nd100.h - the ND-100 subsystem: :PROG and :BPUN on nd100x.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_SUBSYS_ND100_H
#define SX_SUBSYS_ND100_H

#include "subsys.h"

/* ND-100 programs that run at the same time, each on a CPU of its own; the next one waits. A CPU
 * has 4 MB of memory, of which the pages a program uses are taken. */
#define SX_ND100_MACHINES 16

/** @brief The subsystem's table. */
const SxSubsystem *sx_nd100_subsystem(void);

#endif /* SX_SUBSYS_ND100_H */
