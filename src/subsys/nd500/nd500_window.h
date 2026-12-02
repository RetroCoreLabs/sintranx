/*
 * nd500_window.h - the memory of an ND-500 program, for the window call (MON 175B).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_ND500_WINDOW_H
#define SX_ND500_WINDOW_H

#include "wincall.h"

/** @brief SxSubsystem.window_memory: call is the MonContext * of the monitor call. */
SxWinMemory sx_nd500_window_memory(void *call);

#endif /* SX_ND500_WINDOW_H */
