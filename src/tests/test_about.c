/*
 * test_about.c - unit tests for the About text (system/sysinfo.h, system/build_info.h) and MD5
 * (host/sx_md5.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "build_info.h"
#include "sx_md5.h"
#include "sysinfo.h"
#include "test.h"

/* The build info written at this build is filled in. */
static void test_build_info(void)
{
    CHECK(sx_build_version[0] != 0 && strcmp(sx_build_version, "unknown") != 0);
    CHECK(strlen(sx_build_commit) == 40); /* a SHA-1 in hex */
    CHECK(strlen(sx_build_time) == 19);   /* YYYY-MM-DD HH:MM:SS */
    CHECK(sx_build_compiler[0] != 0);
    CHECK(sx_build_host[0] != 0);
    CHECK(sx_build_module_count > 0);
    for (size_t i = 0; i < sx_build_module_count; i++)
    {
        CHECK(sx_build_modules[i].path[0] != 0);
        CHECK(strlen(sx_build_modules[i].commit) == 40);
    }
}

/* Is path one of the build's submodules? */
static int has_module(const char *path)
{
    for (size_t i = 0; i < sx_build_module_count; i++)
    {
        if (strcmp(sx_build_modules[i].path, path) == 0)
        {
            return 1;
        }
    }
    return 0;
}

/* Every "path = " of the repository's .gitmodules is in the list (nested ones come on top). */
static void test_modules_match_gitmodules(void)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    if (src == NULL)
    {
        return;
    }
    char name[1024];
    (void)snprintf(name, sizeof name, "%s/../.gitmodules", src);
    FILE *f = fopen(name, "r");
    CHECK(f != NULL);
    if (f == NULL)
    {
        return;
    }
    char line[512];
    int paths = 0;
    while (fgets(line, sizeof line, f) != NULL)
    {
        const char *p = line;
        while (*p == ' ' || *p == '\t')
        {
            p++;
        }
        if (strncmp(p, "path = ", 7) == 0)
        {
            char path[256];
            (void)snprintf(path, sizeof path, "%s", p + 7);
            path[strcspn(path, "\r\n")] = 0;
            paths++;
            if (!has_module(path))
            {
                fprintf(stderr, "not in the build info: %s\n", path);
                CHECK(0);
            }
        }
    }
    (void)fclose(f);
    CHECK(paths > 0);
}

/* RFC 1321 appendix A.5 test suite. */
static void test_md5(void)
{
    static const struct
    {
        const char *in;
        const char *out;
    } CASES[] = {
        {"", "d41d8cd98f00b204e9800998ecf8427e"},
        {"a", "0cc175b9c0f1b6a831c399e269772661"},
        {"abc", "900150983cd24fb0d6963f7d28e17f72"},
        {"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
        {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
        {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
         "d174ab98d277d9f5a5611c2c9f419d9f"},
        {"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
         "57edf4a22be3c955ac49da2e2107b67a"},
    };
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++)
    {
        SxMd5 m;
        char hex[SX_MD5_HEX];
        sx_md5_begin(&m);
        sx_md5_add(&m, CASES[i].in, strlen(CASES[i].in));
        sx_md5_end(&m, hex);
        CHECK(strcmp(hex, CASES[i].out) == 0);
    }
    char path[1024];
    CHECK(sx_program_path(path, sizeof path) == 0 && path[0] != 0);
    char hex[SX_MD5_HEX];
    CHECK(sx_md5_file(path, hex) == 0 && strlen(hex) == 32);
}

/* The text: the version, the submodules, the MD5, worked out the first time the text is asked for
 * (not at start: a start of the sanitizer build spent 6 s on its 146 MB file, BUGS S102); no
 * filler: it says so. */
static void test_text(void)
{
    static char text[SX_SYSINFO_TEXT_MAX];
    sx_sysinfo_set_live(NULL, NULL);
    const size_t n = sx_sysinfo_text(text, sizeof text);
    CHECK(n > 0 && n < sizeof text - 1); /* not cut */
    CHECK(strstr(text, sx_build_version) != NULL);
    CHECK(strstr(text, "Submodules (git commit)") != NULL);
    CHECK(strstr(text, sx_build_modules[0].path) != NULL);
    CHECK(strstr(text, "  MD5:          ") != NULL && strstr(text, "File:") != NULL);
    CHECK(strstr(text, "The SINTRAN part is not known here.") != NULL);
    char line[160];
    sx_sysinfo_short(line, sizeof line);
    CHECK(strstr(line, sx_build_version) != NULL && strstr(line, sx_build_time) != NULL);
}

const TestCase about_tests[] = {
    {"build_info", test_build_info},
    {"modules_match_gitmodules", test_modules_match_gitmodules},
    {"md5", test_md5},
    {"text", test_text},
    {NULL, NULL},
};
