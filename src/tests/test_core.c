/*
 * test_core.c - unit tests for the SINTRAN core started on the kernel thread (core/core.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <string.h>

#include "core.h"
#include "mon_config.h"
#include "test.h"

static char g_root_seen[256];

/* Runs on the kernel thread: what root does the core have? */
static int read_root(void *arg)
{
    (void)arg;
    const char *r = mon_config_get_sintran_root();
    size_t n = strlen(r);
    if (n >= sizeof g_root_seen)
    {
        return -1;
    }
    memcpy(g_root_seen, r, n + 1);
    return 0;
}

static void test_core_start_stop(void)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_stop(k) == -1); /* not started */
    CHECK(sx_core_start(k, "/srv/sintran-root") == 0);
    CHECK(sx_core_start(k, "/other") == -1); /* one core only */
    int res = -1;
    CHECK(sx_kernel_call(k, read_root, NULL, &res) == 0 && res == 0);
    CHECK(strcmp(g_root_seen, "/srv/sintran-root") == 0);
    CHECK(sx_core_stop(k) == 0);
    CHECK(sx_core_stop(k) == -1);
    sx_kernel_stop(k);
    CHECK(sx_core_start(NULL, NULL) == -1);
}

const TestCase core_tests[] = {
    {"core_start_stop", test_core_start_stop},
    {NULL, NULL},
};
