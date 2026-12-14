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
 *     ENOENT on a missing one), after a slash at its end is taken off. Its back slashes are
 *     turned into forward slashes, the form every
 *     path sintranx builds uses ("%s/%s"). Windows links (junctions, symbolic links) are not
 *     resolved, which realpath does on POSIX.
 */
#ifndef SX_HOST_H
#define SX_HOST_H

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <io.h>
#ifndef PATH_MAX
#define PATH_MAX 260
#endif
#endif

/* SX_PRINTF_FUNC(f, a): the function's argument f is a printf format and the values start at
 * argument a (a = 0 for a va_list function), so the compiler checks every call. The function must
 * hand the format to the C library (vsnprintf, vfprintf), not to SDL_vsnprintf.
 * On MinGW GCC the plain "printf" check is the one for Microsoft's msvcrt printf, which has no
 * %zu. sintranx is built there with __USE_MINGW_ANSI_STDIO=1 (cmake/platform.cmake), so the C
 * library printf is MinGW's own C99 one, and "gnu_printf" is the check that matches it. */
#if defined(__GNUC__) && defined(_WIN32) && !defined(__clang__)
#define SX_PRINTF_FUNC(f, a) __attribute__((format(gnu_printf, f, a)))
#elif defined(__GNUC__)
#define SX_PRINTF_FUNC(f, a) __attribute__((format(printf, f, a)))
#else
#define SX_PRINTF_FUNC(f, a)
#endif

/* Overwrite a secret (a key, a password) with zeros before its memory is given back. Writes
 * through a volatile pointer, which the compiler may not drop as a dead store. The same on every
 * host: explicit_bzero is glibc and BSD only (macOS has none), memset_s is Annex K, which the
 * house C standard does not use (rule 1.2). */
static inline void sx_zero_secret(void *p, size_t n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; i++)
    {
        b[i] = 0u;
    }
}

/* setenv(name, value, 1) / unsetenv(name): 0, or -1 with errno. MinGW has neither; there the
 * C library's _putenv("NAME=value") sets the variable and _putenv("NAME=") takes it away, so
 * getenv() sees the change. Whether _putenv keeps the string or a copy of it is not checked
 * here, so the string is allocated and never freed (a few bytes per call). */
static inline int sx_setenv(const char *name, const char *value)
{
#ifdef _WIN32
    const size_t n = strlen(name) + strlen(value) + 2u;
    char *kv = (char *)malloc(n);
    if (kv == NULL)
    {
        errno = ENOMEM;
        return -1;
    }
    (void)snprintf(kv, n, "%s=%s", name, value);
    return (_putenv(kv) == 0) ? 0 : -1;
#else
    return setenv(name, value, 1);
#endif
}

static inline int sx_unsetenv(const char *name)
{
#ifdef _WIN32
    return sx_setenv(name, "");
#else
    return unsetenv(name);
#endif
}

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
    if (_fullpath(out, path, PATH_MAX) == NULL)
    {
        errno = ENAMETOOLONG;
        return NULL;
    }
    size_t n = 0;
    for (char *p = out; *p != '\0'; p++, n++)
    {
        if (*p == '\\')
        {
            *p = '/';
        }
    }
    /* _fullpath keeps a slash at the end ("x/./" gives "x/"), which realpath never gives; and
     * msvcrt's stat() fails with ENOENT on a folder named with a slash at the end. Taken off,
     * except after a drive ("C:/"). */
    while (n > 3u && out[n - 1u] == '/')
    {
        out[--n] = '\0';
    }
    struct stat st;
    if (stat(out, &st) != 0)
    {
        return NULL; /* errno from stat: ENOENT for a path that is not there */
    }
    return out;
#else
    return realpath(path, out);
#endif
}

/* The file name at the end of a host path: what follows its last separator, or the whole path.
 * On Windows '\' is a separator as well as '/': ndmonlib's path translation writes '\' between
 * the parts there (ndmonlib mon_path.c PATH_SEP, mon_file_table.c), so a program's path from
 * ndmonlib reads like "C:/Temp/sxrun1\SYSTEM\ECHOPROG.BPUN" (BUGS S101). Elsewhere '\' is an
 * ordinary character of a file name. */
static inline const char *sx_path_base(const char *path)
{
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++)
    {
#ifdef _WIN32
        if (*p == '/' || *p == '\\')
#else
        if (*p == '/')
#endif
        {
            base = p + 1;
        }
    }
    return base;
}

#endif
