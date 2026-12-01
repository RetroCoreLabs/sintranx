/*
 * command_lookup.h - find a SINTRAN III command from what was typed, abbreviations included.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The rule, from the SINTRAN III Users Guide (ND-60.050.06, NDInsight Reference-Manuals):
 * "Command names and parameter words may be abbreviated by giving sufficient characters to
 * distinguish it from other permissible values. A special character, the '-', is used to
 * separate words in two or more distinct parts. Any part may be abbreviated as long as it
 * doesn't become ambiguous." Its examples: LOAD, LOAD-B, L-BINARY and LO-BI all give
 * LOAD-BINARY; LIST-FI, L-FIL and LI-FI give LIST-FILE; L alone gives AMBIGUOUS.
 *
 * So the typed name is cut at '-' into parts; part i must be the start of part i of the
 * command; the typed name may have fewer parts than the command, never more. A name that is
 * exactly a full command name is that command even when it is also the start of others: not
 * in the Users Guide, and not measured (src/docs/BUGS.md S3).
 */
#ifndef SX_COMMAND_LOOKUP_H
#define SX_COMMAND_LOOKUP_H

#include <stddef.h>

#define SX_LOOKUP_NONE      (-1) /* no command matches */
#define SX_LOOKUP_AMBIGUOUS (-2) /* more than one command matches */

/**
 * @brief Whether typed (upper case) is an abbreviation of, or equal to, command.
 * @param typed   The name as typed, upper case, no spaces.
 * @param command A full command name.
 * @return 1 when it matches, 0 when it does not or an argument is NULL.
 */
int sx_command_matches(const char *typed, const char *command);

/**
 * @brief Find the command typed among names.
 * @param typed The name as typed; letters are compared without regard to case.
 * @param names The command names.
 * @param count How many names.
 * @return The index in names; SX_LOOKUP_AMBIGUOUS when several match and none equals
 *         typed; SX_LOOKUP_NONE when none matches, typed is empty or too long, or an argument
 *         is NULL.
 */
int sx_command_lookup(const char *typed, const char *const *names, size_t count);

#endif
