/*
 * sx_md5.c - MD5 as RFC 1321 gives it (sx_md5.h), and the running program's path.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sx_md5.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

/* RFC 1321 section 3.4: the shift amounts of each round's steps. */
static const uint8_t SHIFT[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

/* RFC 1321 section 3.4: T[i] = floor(2^32 * abs(sin(i + 1))). */
static const uint32_t T[64] = {
    0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u,
    0xfd469501u, 0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u,
    0xa679438eu, 0x49b40821u, 0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du,
    0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u, 0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
    0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au, 0xfffa3942u, 0x8771f681u, 0x6d9d6122u,
    0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u, 0x289b7ec6u, 0xeaa127fau,
    0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u, 0xf4292244u,
    0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
    0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu,
    0xeb86d391u};

static uint32_t rotl(uint32_t x, unsigned s)
{
    return (x << s) | (x >> (32u - s));
}

/* One 64-byte block (RFC 1321 section 3.4); the words are little-endian. */
static void block(SxMd5 *m, const uint8_t *p)
{
    uint32_t x[16];
    for (unsigned i = 0; i < 16u; i++)
    {
        x[i] = (uint32_t)p[4u * i] | ((uint32_t)p[(4u * i) + 1u] << 8) |
               ((uint32_t)p[(4u * i) + 2u] << 16) | ((uint32_t)p[(4u * i) + 3u] << 24);
    }
    uint32_t a = m->a;
    uint32_t b = m->b;
    uint32_t c = m->c;
    uint32_t d = m->d;
    for (unsigned i = 0; i < 64u; i++)
    {
        uint32_t f;
        unsigned g;
        if (i < 16u)
        {
            f = (b & c) | (~b & d);
            g = i;
        }
        else if (i < 32u)
        {
            f = (d & b) | (~d & c);
            g = ((5u * i) + 1u) & 15u;
        }
        else if (i < 48u)
        {
            f = b ^ c ^ d;
            g = ((3u * i) + 5u) & 15u;
        }
        else
        {
            f = c ^ (b | ~d);
            g = (7u * i) & 15u;
        }
        const uint32_t next = d;
        d = c;
        c = b;
        b = b + rotl(a + f + T[i] + x[g], SHIFT[i]);
        a = next;
    }
    m->a += a;
    m->b += b;
    m->c += c;
    m->d += d;
}

void sx_md5_begin(SxMd5 *m)
{
    /* RFC 1321 section 3.3 */
    m->a = 0x67452301u;
    m->b = 0xefcdab89u;
    m->c = 0x98badcfeu;
    m->d = 0x10325476u;
    m->length = 0;
    m->used = 0;
}

void sx_md5_add(SxMd5 *m, const void *data, size_t n)
{
    const uint8_t *p = data;
    m->length += n;
    while (n > 0)
    {
        const size_t take = (n < 64u - m->used) ? n : 64u - m->used;
        memcpy(m->block + m->used, p, take);
        m->used += take;
        p += take;
        n -= take;
        if (m->used == 64u)
        {
            block(m, m->block);
            m->used = 0;
        }
    }
}

void sx_md5_end(SxMd5 *m, char hex[SX_MD5_HEX])
{
    /* RFC 1321 sections 3.1, 3.2: a 1 bit, zeros to 56 bytes of a block, the bit length. */
    const uint64_t bits = m->length * 8u;
    static const uint8_t ONE = 0x80u;
    static const uint8_t ZERO[64] = {0};
    sx_md5_add(m, &ONE, 1);
    sx_md5_add(m, ZERO, (m->used <= 56u) ? 56u - m->used : 120u - m->used);
    uint8_t len[8];
    for (unsigned i = 0; i < 8u; i++)
    {
        len[i] = (uint8_t)(bits >> (8u * i));
    }
    sx_md5_add(m, len, 8);
    const uint32_t words[4] = {m->a, m->b, m->c, m->d};
    static const char DIGITS[] = "0123456789abcdef";
    for (unsigned i = 0; i < 16u; i++)
    {
        const uint8_t byte = (uint8_t)(words[i / 4u] >> (8u * (i % 4u)));
        hex[2u * i] = DIGITS[byte >> 4];
        hex[(2u * i) + 1u] = DIGITS[byte & 15u];
    }
    hex[32] = 0;
}

int sx_md5_file(const char *path, char hex[SX_MD5_HEX])
{
    hex[0] = 0;
    FILE *f = (path != NULL) ? fopen(path, "rb") : NULL;
    if (f == NULL)
    {
        return -1;
    }
    SxMd5 m;
    sx_md5_begin(&m);
    uint8_t buf[65536];
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, f)) > 0)
    {
        sx_md5_add(&m, buf, got);
    }
    const int bad = ferror(f);
    (void)fclose(f);
    if (bad)
    {
        return -1;
    }
    sx_md5_end(&m, hex);
    return 0;
}

int sx_program_path(char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return -1;
    }
    out[0] = 0;
#if defined(_WIN32)
    const DWORD got = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (got == 0 || got >= n)
    {
        out[0] = 0;
        return -1;
    }
    return 0;
#elif defined(__APPLE__)
    uint32_t size = (uint32_t)n;
    if (_NSGetExecutablePath(out, &size) != 0)
    {
        out[0] = 0;
        return -1;
    }
    return 0;
#else
    const ssize_t got = readlink("/proc/self/exe", out, n - 1);
    if (got <= 0 || (size_t)got >= n - 1) /* n - 1 bytes: it may have been cut */
    {
        out[0] = 0;
        return -1;
    }
    out[got] = 0;
    return 0;
#endif
}
