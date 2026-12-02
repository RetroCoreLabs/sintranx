/*
 * test_subsys.c - unit tests for the subsystems (subsys/subsys.h): the registry.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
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

const TestCase subsys_tests[] = {
    {"subsys_registry", test_registry},
    {NULL, NULL},
};
