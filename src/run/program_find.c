/*
 * program_find.c - the program file a typed name means (see program_find.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "program_find.h"

#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int rank_entry(const char *entry, const char *name)
{
    if (strcasecmp(entry, name) == 0)
    {
        return 0;
    }
    const char *dot = strrchr(entry, '.');
    if (dot == NULL || (size_t)(dot - entry) != strlen(name) ||
        strncasecmp(entry, name, (size_t)(dot - entry)) != 0)
    {
        return 99;
    }
    if (strcasecmp(dot, ".bpun") == 0)
    {
        return 1;
    }
    if (strcasecmp(dot, ".prog") == 0)
    {
        return 2;
    }
    if (strcasecmp(dot, ".dom") == 0)
    {
        return 3;
    }
    return 99;
}

static bool is_side_file(const char *entry)
{
    const size_t n = strlen(entry);
    return n > 4 && strcasecmp(entry + n - 4, ".xat") == 0;
}

static bool is_regular(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

SxProgKind sx_program_find(const char *dir, const char *name, char *out, size_t size)
{
    if (dir == NULL || name == NULL || name[0] == '\0' || out == NULL || size == 0 ||
        strchr(name, '/') != NULL)
    {
        return SX_PROG_NONE;
    }
    DIR *d = opendir(dir);
    if (d == NULL)
    {
        return SX_PROG_NONE;
    }
    char best[256] = "";
    int best_rank = 99;
    const struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (is_side_file(e->d_name))
        {
            continue;
        }
        const int rank = rank_entry(e->d_name, name);
        if (rank < best_rank)
        {
            best_rank = rank;
            (void)snprintf(best, sizeof best, "%s", e->d_name);
        }
    }
    (void)closedir(d);
    if (best_rank == 99)
    {
        return SX_PROG_NONE;
    }
    const int n = snprintf(out, size, "%s/%s", dir, best);
    if (n < 0 || (size_t)n >= size || !is_regular(out))
    {
        return SX_PROG_NONE;
    }
    const char *dot = strrchr(best, '.');
    return (dot != NULL && strcasecmp(dot, ".dom") == 0) ? SX_PROG_ND500 : SX_PROG_ND100;
}

SxProgKind sx_program_kind(const char *path)
{
    if (path == NULL)
    {
        return SX_PROG_NONE;
    }
    const char *dot = strrchr(path, '.');
    if (dot != NULL && strcasecmp(dot, ".dom") == 0)
    {
        return SX_PROG_ND500;
    }
    return SX_PROG_ND100;
}
