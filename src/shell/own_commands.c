/*
 * own_commands.c - the commands sintranx carries out itself (see own_commands.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "own_commands.h"

const char *const g_sx_own_commands[] = {"EXPLAIN", "DESCRIBE"};

const size_t g_sx_own_command_count = sizeof g_sx_own_commands / sizeof g_sx_own_commands[0];
