/*
 * sx_files.c - a new temporary folder and a folder tree taken away, on every host (sx_files.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sx_files.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "sx_host.h"

#ifdef _WIN32
/* How many names are tried before giving up; each one that is taken is EEXIST. */
#define TEMP_TRIES 100

/* GetTempPath() with forward slashes and no slash at the end: 0, or -1 with errno. */
static int temp_base(char *out, size_t n)
{
    const DWORD len = GetTempPathA((DWORD)n, out);
    if (len == 0u || (size_t)len >= n)
    {
        errno = ENAMETOOLONG;
        return -1;
    }
    for (size_t i = 0; i < len; i++)
    {
        if (out[i] == '\\')
        {
            out[i] = '/';
        }
    }
    if (len > 1u && out[len - 1u] == '/')
    {
        out[len - 1u] = '\0';
    }
    return 0;
}
#endif

int sx_temp_dir_make(char *out, size_t n, const char *prefix)
{
    if (out == NULL || prefix == NULL || n == 0u)
    {
        errno = EINVAL;
        return -1;
    }
#ifdef _WIN32
    char base[PATH_MAX];
    if (temp_base(base, sizeof base) != 0)
    {
        return -1;
    }
    static unsigned s_count;
    const unsigned pid = (unsigned)GetCurrentProcessId();
    for (unsigned t = 0; t < TEMP_TRIES; t++)
    {
        const unsigned stamp = (unsigned)GetTickCount64() ^ (s_count++ * 2654435761u);
        const int k = snprintf(out, n, "%s/%s%04x%08x", base, prefix, pid & 0xFFFFu, stamp + t);
        if (k < 0 || (size_t)k >= n)
        {
            errno = ENAMETOOLONG;
            return -1;
        }
        if (sx_mkdir(out, 0700u) == 0)
        {
            return 0;
        }
        if (errno != EEXIST)
        {
            return -1;
        }
    }
    errno = EEXIST;
    return -1;
#else
    const char *base = getenv("TMPDIR");
    if (base == NULL || base[0] == '\0')
    {
        base = "/tmp";
    }
    /* macOS sets TMPDIR with a slash at the end (/var/folders/../T/): not doubled. */
    size_t blen = strlen(base);
    while (blen > 1u && base[blen - 1u] == '/')
    {
        blen--;
    }
    const int k = snprintf(out, n, "%.*s/%sXXXXXX", (int)blen, base, prefix);
    if (k < 0 || (size_t)k >= n)
    {
        errno = ENAMETOOLONG;
        return -1;
    }
    return (mkdtemp(out) != NULL) ? 0 : -1;
#endif
}

int sx_file_replace(const char *from, const char *to)
{
    if (from == NULL || to == NULL)
    {
        errno = EINVAL;
        return -1;
    }
#ifdef _WIN32
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0)
    {
        return 0;
    }
    const DWORD e = GetLastError();
    errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ENOENT
            : (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION) ? EACCES
                                                                           : EIO;
    return -1;
#else
    return rename(from, to);
#endif
}

/* stat of the entry itself, not of what a link points at (Windows: no links to follow here). */
static int entry_stat(const char *path, struct stat *st)
{
#ifdef _WIN32
    return stat(path, st);
#else
    return lstat(path, st);
#endif
}

int sx_tree_remove(const char *path)
{
    if (path == NULL)
    {
        errno = EINVAL;
        return -1;
    }
    struct stat st;
    if (entry_stat(path, &st) != 0)
    {
        return (errno == ENOENT) ? 0 : -1;
    }
    if (!S_ISDIR(st.st_mode))
    {
        return remove(path);
    }
    DIR *d = opendir(path);
    if (d == NULL)
    {
        return -1;
    }
    int rc = 0;
    for (;;)
    {
        const struct dirent *e = readdir(d);
        if (e == NULL)
        {
            break;
        }
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
        {
            continue;
        }
        char child[PATH_MAX];
        const int k = snprintf(child, sizeof child, "%s/%s", path, e->d_name);
        if (k < 0 || (size_t)k >= sizeof child)
        {
            errno = ENAMETOOLONG;
            rc = -1;
            continue;
        }
        if (sx_tree_remove(child) != 0)
        {
            rc = -1;
        }
    }
    (void)closedir(d);
    if (rc != 0)
    {
        return -1;
    }
    return rmdir(path);
}
