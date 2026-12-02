/*
 * commands_table.h - the SINTRAN III command names, made by the build from ndmonlib's
 * metadata/sintran_commands.txt (the 252 commands HELP,,, printed on lane 2).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_COMMANDS_TABLE_H
#define SX_COMMANDS_TABLE_H

#include <stddef.h>

/* Full command names, upper case, in the order HELP,,, printed them. */
extern const char *const g_sx_command_names[];
extern const size_t g_sx_command_count;

#endif
