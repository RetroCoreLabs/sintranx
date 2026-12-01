/*
 * test_main.c - the unit test runner. `sintranx_unit_tests <filter>` runs only the tests
 * whose name contains <filter>. Exit 0 when every test run passed.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "test.h"

#include <stdio.h>
#include <string.h>

int g_test_failures;

static const TestCase *const SUITES[] = {CONSOLE_TESTS, SHELL_TESTS, WM_TESTS,
                                            TASKS_TESTS, KERNEL_TESTS, CORE_TESTS};

int main(int argc, char **argv)
{
    const char *filter = argc > 1 ? argv[1] : NULL;
    int run = 0;
    int failed = 0;
    for (size_t s = 0; s < sizeof SUITES / sizeof SUITES[0]; s++)
    {
        for (const TestCase *t = SUITES[s]; t->name != NULL; t++)
        {
            if (filter != NULL && strstr(t->name, filter) == NULL)
            {
                continue;
            }
            int before = g_test_failures;
            t->fn();
            run++;
            if (g_test_failures != before)
            {
                failed++;
                printf("FAIL %s\n", t->name);
            }
        }
    }
    printf("%d tests, %d failed\n", run, failed);
    return failed == 0 && run > 0 ? 0 : 1;
}
