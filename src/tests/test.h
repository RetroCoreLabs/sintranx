/*
 * test.h - a small unit test frame: CHECK records a failure with file and line and goes on.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_TEST_H
#define SX_TEST_H

#include <stdio.h>

typedef struct
{
    const char *name;
    void (*fn)(void);
} TestCase;

extern int g_test_failures;
/* argv[0] of the test program, for a test that runs it again as a child (test_run.c). */
extern const char *g_test_argv0;
/* The child round of test_run.c test_settings_after_restart: 0 passed, 1 failed. */
int test_run_restart_child(const char *dir, const char *round);

#define CHECK(cond)                                                                            \
    do                                                                                         \
    {                                                                                          \
        if (!(cond))                                                                           \
        {                                                                                      \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                    \
            g_test_failures++;                                                                 \
        }                                                                                      \
    } while (0)

/* Each test file exports one list ending in {NULL, NULL}. */
extern const TestCase console_tests[];
extern const TestCase shell_tests[];
extern const TestCase wm_tests[];
extern const TestCase tasks_tests[];
extern const TestCase kernel_tests[];
extern const TestCase core_tests[];
extern const TestCase snx_tests[];
extern const TestCase run_tests[];
extern const TestCase mcp_tests[];
extern const TestCase native_tests[];
extern const TestCase files_tests[];
extern const TestCase wincall_tests[];
extern const TestCase proc_tests[];
extern const TestCase tek_tests[];
extern const TestCase editor_tests[];
extern const TestCase subsys_tests[];
extern const TestCase ssh_tests[];
extern const TestCase session_tests[];
extern const TestCase page_tests[];
extern const TestCase logout_tests[];
extern const TestCase password_tests[];
extern const TestCase gfx_tests[];
extern const TestCase draw_tests[];
extern const TestCase admin_tests[];
extern const TestCase services_tests[];
extern const TestCase svcadmin_tests[];
extern const TestCase fa_tests[]; /* only with SX_HAVE_FA */
extern const TestCase xlink_tests[]; /* only with SX_HAVE_XLINK */
extern const TestCase usertool_tests[];
extern const TestCase termtool_tests[];
extern const TestCase drivetool_tests[];
extern const TestCase inspect_tests[];
extern const TestCase vm_tests[];
extern const TestCase keystool_tests[];
extern const TestCase layout_tests[];
extern const TestCase pointer_tests[];
extern const TestCase tad_tests[];
extern const TestCase help_tests[];
extern const TestCase host_tests[];
extern const TestCase about_tests[];
extern const TestCase discs_tests[];
#define CONSOLE_TESTS console_tests
#define SHELL_TESTS   shell_tests
#define WM_TESTS      wm_tests
#define TASKS_TESTS   tasks_tests
#define KERNEL_TESTS  kernel_tests
#define CORE_TESTS    core_tests
#define RUN_TESTS     run_tests
#define MCP_TESTS     mcp_tests
#define NATIVE_TESTS  native_tests
#define FILES_TESTS   files_tests
#define WINCALL_TESTS wincall_tests
#define PROC_TESTS    proc_tests
#define TEK_TESTS     tek_tests
#define EDITOR_TESTS  editor_tests
#define SUBSYS_TESTS  subsys_tests
#define SESSION_TESTS session_tests
#define PAGE_TESTS    page_tests
#define LOGOUT_TESTS  logout_tests
#define PASSWORD_TESTS password_tests

#endif
