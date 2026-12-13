/*
 * sx_host.h - the host's folders and paths, the same call on Linux, macOS and Windows.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Windows differences hidden here:
 *   - mkdir() takes no mode (MinGW's <io.h> mkdir(path)); a new folder there gets the rights of
 *     the folder it is in, so the mode is not used;
 *   - there is no realpath(): _fullpath() makes the path absolute and takes "." and ".." away,
 *     but does not look at the disk, so the path is also checked to exist (realpath fails with
 *     ENOENT on a missing one). Its back slashes are turned into forward slashes, the form every
 *     path sintranx builds uses ("%s/%s"). Windows links (junctions, symbolic links) are not
 *     resolved, which realpath does on POSIX.
 */
#ifndef SX_HOST_H
#define SX_HOST_H

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <io.h>
#ifndef PATH_MAX
#define PATH_MAX 260
#endif
#endif

/* Make one folder (its parent must be there). 0, or -1 with errno (EEXIST: it is there). */
static inline int sx_mkdir(const char *path, unsigned mode)
{
#ifdef _WIN32
    (void)mode;
    return mkdir(path);
#else
    return mkdir(path, (mode_t)mode);
#endif
}

/* realpath(path, out) with out at least PATH_MAX bytes: out, or NULL with errno. */
static inline char *sx_realpath(const char *path, char *out)
{
#ifdef _WIN32
    struct stat st;
    if (stat(path, &st) != 0)
    {
        return NULL; /* errno from stat: ENOENT for a path that is not there */
    }
    if (_fullpath(out, path, PATH_MAX) == NULL)
    {
        errno = ENAMETOOLONG;
        return NULL;
    }
    for (char *p = out; *p != '\0'; p++)
    {
        if (*p == '\\')
        {
            *p = '/';
        }
    }
    return out;
#else
    return realpath(path, out);
#endif
}

#endif
