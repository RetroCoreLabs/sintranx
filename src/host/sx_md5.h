/*
 * sx_md5.h - MD5 (RFC 1321) of a file, and the path of the running program, for the About
 * window's line "Program MD5" (system/sysinfo.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_MD5_H
#define SX_MD5_H

#include <stddef.h>
#include <stdint.h>

#define SX_MD5_HEX 33 /* 32 hex digits and the NUL */

/** The state of an MD5 sum in progress. */
typedef struct
{
    uint32_t a, b, c, d;
    uint64_t length; /* bytes so far */
    uint8_t block[64];
    size_t used; /* bytes of block in use */
} SxMd5;

void sx_md5_begin(SxMd5 *m);
void sx_md5_add(SxMd5 *m, const void *data, size_t n);
/** @brief Ends the sum; hex gets 32 lower-case hex digits. */
void sx_md5_end(SxMd5 *m, char hex[SX_MD5_HEX]);

/**
 * @brief The MD5 of a whole file.
 * @return 0, or -1 when the file cannot be read (hex is then "").
 */
int sx_md5_file(const char *path, char hex[SX_MD5_HEX]);

/**
 * @brief The full path of the running program: /proc/self/exe on Linux,
 *        GetModuleFileNameA on Windows, _NSGetExecutablePath on macOS.
 * @return 0, or -1 when the host does not say (out is then "").
 */
int sx_program_path(char *out, size_t n);

#endif /* SX_MD5_H */
