/*
 * command_lookup.c - find a SINTRAN III command from what was typed (see command_lookup.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "command_lookup.h"

#include <ctype.h>
#include <string.h>

#define TYPED_MAX 80 /* longer than any command name */

int sx_command_matches(const char *typed, const char *command)
{
    if (typed == NULL || command == NULL || typed[0] == '\0')
    {
        return 0;
    }
    const char *t = typed;
    const char *c = command;
    for (;;)
    {
        /* This part of typed must be the start of this part of command. */
        while (*t != '\0' && *t != '-')
        {
            if (*t != *c)
            {
                return 0;
            }
            t++;
            c++;
        }
        if (*t == '\0')
        {
            return 1; /* typed has no more parts; command may have more */
        }
        /* typed goes on to its next part: skip the rest of this command part. */
        while (*c != '\0' && *c != '-')
        {
            c++;
        }
        if (*c == '\0')
        {
            return 0; /* typed has more parts than command */
        }
        t++;
        c++;
    }
}

int sx_command_lookup(const char *typed, const char *const *names, size_t count)
{
    if (typed == NULL || names == NULL)
    {
        return SX_LOOKUP_NONE;
    }
    char upper[TYPED_MAX + 1];
    size_t n = strlen(typed);
    if (n == 0 || n > TYPED_MAX)
    {
        return SX_LOOKUP_NONE;
    }
    for (size_t i = 0; i < n; i++)
    {
        upper[i] = (char)toupper((unsigned char)typed[i]);
    }
    upper[n] = '\0';

    int found = SX_LOOKUP_NONE;
    for (size_t i = 0; i < count; i++)
    {
        if (strcmp(upper, names[i]) == 0)
        {
            return (int)i; /* a full name wins (BUGS.md S3) */
        }
        if (sx_command_matches(upper, names[i]) != 0)
        {
            found = (found == SX_LOOKUP_NONE) ? (int)i : SX_LOOKUP_AMBIGUOUS;
        }
    }
    return found;
}
