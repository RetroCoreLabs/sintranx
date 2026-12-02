/*
 * test_subsys.c - unit tests for the subsystems (subsys/subsys.h): the registry, and that only
 * a subsystem's own folder includes its emulator's headers.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw */
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "subsys.h"
#include "test.h"

/* ---- the registry ---- */

static char s_log[64]; /* what came up and went down, in order */

static void note(char c)
{
    const size_t n = strlen(s_log);
    if (n + 1 < sizeof s_log)
    {
        s_log[n] = c;
        s_log[n + 1] = '\0';
    }
}

static SxClaim claims_a(const char *path)
{
    return (strstr(path, ".A") != NULL) ? SX_CLAIM_TYPE : SX_CLAIM_OTHER;
}

static SxClaim claims_b(const char *path)
{
    return (strstr(path, ".B") != NULL) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static void *up_a(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    note('A');
    return &s_log[0];
}

static void *up_b(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    note('B');
    return &s_log[1];
}

static void *up_fails(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)snprintf(why, whyn, "no machine here");
    return NULL;
}

static void down(void *state)
{
    note((state == &s_log[0]) ? 'a' : 'b');
}

static void test_registry(void)
{
    static const SxSubsystem A = {
        .name = "A", .places = 1, .claims = claims_a, .bring_up = up_a, .take_down = down};
    static const SxSubsystem B = {
        .name = "B", .places = 1, .claims = claims_b, .bring_up = up_b, .take_down = down};
    static const SxSubsystem BAD = {
        .name = "C", .places = 1, .claims = claims_b, .bring_up = up_fails, .take_down = down};
    s_log[0] = '\0';
    char why[64] = "";
    SxSubsystems *ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_for(ss, "X.A", NULL) == NULL); /* none yet */
    CHECK(sx_subsystems_add(ss, &A, why, sizeof why) == 0);
    CHECK(sx_subsystems_add(ss, &B, why, sizeof why) == 0);
    CHECK(sx_subsystems_add(ss, &BAD, why, sizeof why) == -1);
    CHECK(strcmp(why, "no machine here") == 0);
    void *state = NULL;
    CHECK(sx_subsystems_for(ss, "X.B", &state) == &B && state == &s_log[1]);
    CHECK(sx_subsystems_for(ss, "X.A", &state) == &A && state == &s_log[0]);
    CHECK(sx_subsystems_for(ss, "X.C", NULL) == &A); /* nobody's type: the one that takes others */
    sx_subsystems_destroy(ss);
    CHECK(strcmp(s_log, "ABba") == 0); /* the one that failed has nothing to take down */
}

/* ---- the emulators' headers ---- */

#define NAMES_MAX 2048

typedef struct
{
    char names[NAMES_MAX][64];
    size_t count;
} Names;

static Names s_own;  /* the headers of sintranx and of ndmonlib */
static Names s_emu;  /* the headers of one emulator */
static Names *s_fill;
static const char *s_skip; /* a part of a path that is not looked at */

static bool has_name(const Names *n, const char *name)
{
    for (size_t i = 0; i < n->count; i++)
    {
        if (strcmp(n->names[i], name) == 0)
        {
            return true;
        }
    }
    return false;
}

static int add_header(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    const char *name = path + ftw->base;
    const size_t len = strlen(name);
    if (flag == FTW_F && len > 2 && strcmp(name + len - 2, ".h") == 0 && len < 64 &&
        (s_skip == NULL || strstr(path, s_skip) == NULL) && !has_name(s_fill, name))
    {
        CHECK(s_fill->count < NAMES_MAX);
        if (s_fill->count < NAMES_MAX)
        {
            (void)snprintf(s_fill->names[s_fill->count++], 64, "%s", name);
        }
    }
    return 0;
}

static void collect(Names *to, const char *src, const char *folder, const char *skip)
{
    char dir[1024];
    (void)snprintf(dir, sizeof dir, "%s/%s", src, folder);
    s_fill = to;
    s_skip = skip;
    CHECK(nftw(dir, add_header, 32, FTW_PHYS) == 0);
}

static const char *s_owner;  /* "/subsys/nd100/": the folder that may include them */
static size_t s_files;       /* source files read */

/* One of sintranx's own source files: none of its includes is a header of the emulator. */
static int check_file(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)ftw;
    const size_t len = strlen(path);
    if (flag != FTW_F || len < 2 ||
        (strcmp(path + len - 2, ".c") != 0 && strcmp(path + len - 2, ".h") != 0) ||
        strstr(path, "/external/") != NULL || strstr(path, "/docs/") != NULL ||
        strstr(path, s_owner) != NULL)
    {
        return 0;
    }
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    if (f == NULL)
    {
        return 0;
    }
    s_files++;
    char line[512];
    while (fgets(line, sizeof line, f) != NULL)
    {
        char name[256];
        if (sscanf(line, " # include %*[\"<]%255[^\">]", name) != 1)
        {
            continue;
        }
        const char *slash = strrchr(name, '/');
        const char *base = (slash != NULL) ? slash + 1 : name;
        const bool bad = has_name(&s_emu, base) && !has_name(&s_own, base);
        if (bad)
        {
            printf("%s includes %s\n", path, name);
        }
        CHECK(!bad);
    }
    (void)fclose(f);
    return 0;
}

static void check_includes(const char *emulator, const char *owner)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    if (src == NULL)
    {
        return;
    }
    s_own.count = 0;
    s_emu.count = 0;
    collect(&s_own, src, ".", "/external/");
    collect(&s_own, src, "external/ndmonlib/include", NULL);
    collect(&s_emu, src, emulator, NULL);
    CHECK(s_own.count > 20 && s_emu.count > 20);
    s_owner = owner;
    s_files = 0;
    CHECK(nftw(src, check_file, 32, FTW_PHYS) == 0);
    CHECK(s_files > 40);
}

/* Only subsys/nd100 includes nd100x. */
static void test_nd100_includes(void)
{
    check_includes("external/nd100x/src", "/subsys/nd100/");
}

/* Only subsys/nd500 includes nd500x. */
static void test_nd500_includes(void)
{
    check_includes("external/nd100x/external/nd500x/src", "/subsys/nd500/");
}

const TestCase subsys_tests[] = {
    {"subsys_registry", test_registry},
    {"subsys_nd100_includes", test_nd100_includes},
    {"subsys_nd500_includes", test_nd500_includes},
    {NULL, NULL},
};
