/*
 * nd500.h - the ND-500 subsystem: :DOM on nd500x.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_SUBSYS_ND500_H
#define SX_SUBSYS_ND500_H

#include "subsys.h"

/* ND-500 programs that run at the same time, each on a machine of its own; the next one waits. A
 * machine is 16 MB of memory, of which the pages a program uses are taken. */
#define SX_ND500_MACHINES 16

/** @brief The subsystem's table. */
const SxSubsystem *sx_nd500_subsystem(void);

#endif /* SX_SUBSYS_ND500_H */
