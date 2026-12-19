/*
 * test_main.c - the unit test runner.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Usage: sintranx_unit_tests [--suite NAME] [FILTER]
 * Runs every test, or one suite's tests, or the tests whose name contains FILTER. Exit 0 when
 * at least one test ran and none failed. ctest runs each suite as its own entry
 * (CMakeLists.txt SX_SUITES), as nd100x registers one ctest entry per test program. An unknown
 * suite name is an error, so a renamed suite fails instead of passing with nothing run.
 */
#include "test.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int g_test_failures;

typedef struct
{
    const char *name; /* the --suite name; CMakeLists.txt SX_SUITES lists the same names */
    const TestCase *tests;
} Suite;

static const Suite SUITES[] = {
    {"console", CONSOLE_TESTS}, {"shell", SHELL_TESTS},       {"wm", WM_TESTS},
    {"tasks", TASKS_TESTS},     {"kernel", KERNEL_TESTS},     {"core", CORE_TESTS},
    {"run", RUN_TESTS},         {"mcp", MCP_TESTS},           {"native", NATIVE_TESTS},
    {"files", FILES_TESTS},     {"wincall", WINCALL_TESTS},   {"proc", PROC_TESTS},
    {"tek", TEK_TESTS},         {"editor", EDITOR_TESTS},
#ifdef SX_HAVE_SSH
    {"ssh", ssh_tests},
#endif
#ifdef SX_HAVE_FA
    {"fa", fa_tests},
#endif
#ifdef SX_HAVE_XLINK
    {"xlink", xlink_tests},
#endif
    {"subsys", SUBSYS_TESTS},   {"session", SESSION_TESTS},   {"page", PAGE_TESTS},
    {"logout", LOGOUT_TESTS},   {"password", PASSWORD_TESTS}, {"gfx", gfx_tests},
    {"draw", draw_tests},       {"admin", admin_tests},     {"services", services_tests},
    {"svcadmin", svcadmin_tests}, {"usertool", usertool_tests}, {"termtool", termtool_tests}, {"drivetool", drivetool_tests}, {"inspect", inspect_tests}, {"keystool", keystool_tests}, {"layout", layout_tests}, {"pointer", pointer_tests},
    {"snx", snx_tests},         {"vm", vm_tests},           {"tad", tad_tests},
    {"help", help_tests},       {"host", host_tests}, {"about", about_tests}, {"discs", discs_tests},
};

/* Run the tests of one suite that match filter (NULL: all); adds to run and failed. */
static void run_suite(const Suite *s, const char *filter, int *run, int *failed)
{
    for (const TestCase *t = s->tests; t->name != NULL; t++)
    {
        if (filter != NULL && strstr(t->name, filter) == NULL)
        {
            continue;
        }
        /* Each case's name is printed and flushed BEFORE it runs, and its time after: when ctest
         * stops a suite at its time limit, the output it keeps names the case that did not end
         * (BUGS S101: the Windows CI job showed only "Timeout 300 s"). */
        printf("START %s\n", t->name);
        (void)fflush(stdout);
        const time_t started = time(NULL);
        const int before = g_test_failures;
        t->fn();
        (*run)++;
        const long seconds = (long)(time(NULL) - started);
        if (g_test_failures != before)
        {
            (*failed)++;
            printf("FAIL %s (%ld s)\n", t->name, seconds);
        }
        else
        {
            printf("ok %s (%ld s)\n", t->name, seconds);
        }
        (void)fflush(stdout);
    }
}

const char *g_test_argv0 = "";

int main(int argc, char **argv)
{
    g_test_argv0 = argv[0];
    /* A child round of test_run.c's restart test (test_run_restart_child). */
    if (argc == 4 && strcmp(argv[1], "--restart-round") == 0)
    {
        return test_run_restart_child(argv[2], argv[3]);
    }
    const char *suite = NULL;
    const char *filter = NULL;
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--suite") == 0 && i + 1 < argc)
        {
            i++;
            suite = argv[i];
        }
        else
        {
            filter = argv[i];
        }
    }
    bool suite_found = (suite == NULL);
    int run = 0;
    int failed = 0;
    for (size_t s = 0; s < sizeof SUITES / sizeof SUITES[0]; s++)
    {
        if (suite != NULL && strcmp(suite, SUITES[s].name) != 0)
        {
            continue;
        }
        suite_found = true;
        run_suite(&SUITES[s], filter, &run, &failed);
    }
    if (!suite_found)
    {
        printf("no suite named %s\n", suite);
        return 1;
    }
    printf("%d tests, %d failed\n", run, failed);
    return (failed == 0 && run > 0) ? 0 : 1;
}
