/*
 * system_file.c - reading a file of user SYSTEM (see system_file.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "system_file.h"

#include <stdio.h>
#include <strings.h>
#include <sys/stat.h>

#include "mon_config.h"
#include "mon_file_rights.h"
#include "mon_file_table.h"
#include "mon_path.h"

/* May anybody but SYSTEM and owner write the file? -1: yes, or it cannot be told; why says
 * which. */
static int only_owner_writes(const char *spec, const char *path, const char *owner, char *why,
                             size_t whyn)
{
    char user[64];
    size_t i = 0;
    for (; mon_config_get_user_at(i, user, sizeof user) == 1; i++)
    {
        unsigned tier = 0;
        char because[256] = "";
        if (strcasecmp(user, "SYSTEM") == 0 || strcasecmp(user, owner) == 0)
        {
            continue;
        }
        if (mon_rights_for_user(path, user, &tier, because, sizeof because) != 0)
        {
            (void)snprintf(why, whyn, "%s: %s", spec, because);
            return -1;
        }
        if ((tier & (MON_RIGHT_W | MON_RIGHT_A | MON_RIGHT_D)) != 0u)
        {
            (void)snprintf(why, whyn, "%s: user %s may change it", spec, user);
            return -1;
        }
    }
    if (i == 0)
    {
        (void)snprintf(why, whyn, "%s: there is no user list to look at", spec);
        return -1;
    }
    return 0;
}

int sx_system_file_load(const char *name, const char *type, size_t max, uint8_t **text, size_t *n,
                        char *why, size_t whyn)
{
    return sx_user_file_load("SYSTEM", name, type, max, text, n, why, whyn);
}

int sx_user_file_load(const char *owner, const char *name, const char *type, size_t max,
                      uint8_t **text, size_t *n, char *why, size_t whyn)
{
    char spec[64];
    char path[1024];
    struct stat st;
    (void)snprintf(spec, sizeof spec, "%s:%s", name, type);
    if (mon_translate_path(name, type, path, sizeof path) != 0 || stat(path, &st) != 0)
    {
        return 0; /* there is none */
    }
    if (only_owner_writes(spec, path, owner, why, whyn) != 0)
    {
        return -1;
    }
    if (mon_file_host_load(path, max, text, n) != 0)
    {
        (void)snprintf(why, whyn, "%s: it cannot be read, or is too long", spec);
        return -1;
    }
    return 1;
}
