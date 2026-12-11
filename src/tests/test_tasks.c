/*
 * test_tasks.c - unit tests for the task list (system/tasks.h).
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

#include "tasks.h"
#include "test.h"

#define ROWS 25
#define COLS 80

static char g_grid[ROWS][COLS];
static char g_row[COLS + 1];

/* Row r of the formatted list without trailing blanks. */
static const char *row(int r)
{
    memcpy(g_row, g_grid[r], COLS);
    int n = COLS;
    while (n > 0 && g_row[n - 1] == ' ')
    {
        n--;
    }
    g_row[n] = '\0';
    return g_row;
}

static void test_tasks_empty(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    CHECK(sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, COLS) == 11);
    CHECK(strcmp(row(0), "User programs") == 0);
    CHECK(strcmp(row(1), "  (none)") == 0);
    CHECK(strcmp(row(2), "") == 0);
    CHECK(strcmp(row(3), "RT programs") == 0);
    CHECK(strcmp(row(6), "Services") == 0);
    CHECK(strcmp(row(7), "  (none)") == 0);
    CHECK(strcmp(row(9), "System parts (no user started them)") == 0);
    CHECK(strcmp(row(10), "  (none)") == 0);
    sx_tasks_destroy(t);
}

static void test_tasks_add_change_remove(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    int a = sx_tasks_add(t, SX_TASK_USER, "TERM 1", "local", "shell", 0);
    int b = sx_tasks_add(t, SX_TASK_SYSTEM, "Desktop", "", "UI thread", 0);
    int c = sx_tasks_add(t, SX_TASK_USER, "TERM 2", "local", "shell", 0);
    CHECK(a > 0 && b > a && c > b);
    CHECK(sx_tasks_count(t, SX_TASK_USER) == 2 && sx_tasks_count(t, SX_TASK_RT) == 0);
    CHECK(sx_tasks_set_what(t, c, "LIST-FILES") == 0);
    (void)sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, COLS);
    /* name column 8 wide (at least), owner 6 (at least): the longest entries are shorter */
    CHECK(strcmp(row(1), "  TERM 1   local  shell") == 0);
    CHECK(strcmp(row(2), "  TERM 2   local  LIST-FILES") == 0);
    CHECK(strcmp(row(11), "  Desktop         UI thread") == 0);
    CHECK(sx_tasks_remove(t, a) == 0);
    CHECK(sx_tasks_remove(t, a) == -1);
    CHECK(sx_tasks_set_what(t, a, "x") == -1);
    (void)sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, COLS);
    CHECK(strncmp(row(1), "  TERM 2", 8) == 0);
    int d = sx_tasks_add(t, SX_TASK_RT, "RT", "", "", 0);
    CHECK(d > c); /* ids are never reused */
    sx_tasks_destroy(t);
}

static void test_tasks_limits(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    CHECK(sx_tasks_add(t, SX_TASK_GROUPS, "x", "", "", 0) == -1);
    CHECK(sx_tasks_add(t, SX_TASK_USER, NULL, "", "", 0) == -1);
    CHECK(sx_tasks_add(NULL, SX_TASK_USER, "x", "", "", 0) == -1);
    for (int i = 0; i < SX_TASKS_MAX; i++)
    {
        CHECK(sx_tasks_add(t, SX_TASK_USER, "x", "", "", 0) > 0);
    }
    CHECK(sx_tasks_add(t, SX_TASK_USER, "x", "", "", 0) == -1); /* full */
    /* More rows than fit: the list stops at the last row. */
    CHECK(sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, COLS) == ROWS);
    CHECK(sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", NULL, ROWS, COLS) == -1);
    sx_tasks_destroy(t);
}

/* The list of one session: its user programs, its user's RT programs, the system parts. */
static void test_tasks_session(void)
{
    SxLogins *l = sx_logins_create();
    char why[128];
    const uint32_t a = sx_login_start(l, "GUEST", SX_LOGIN_SSH, why, sizeof why);
    const uint32_t b = sx_login_start(l, "SYSTEM", SX_LOGIN_SSH, why, sizeof why);
    SxTasks *t = sx_tasks_create(l);
    CHECK(sx_tasks_add(t, SX_TASK_USER, "TERM 1", "GUEST", "shell", a) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_USER, "TERM 2", "SYSTEM", "shell", b) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_RT, "RTG", "GUEST", "", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_RT, "RTS", "RT", "", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SYSTEM, "Desktop", "", "", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SERVICE, "ssh server", "", "stopped", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SERVICE, "x", "", "", a) == -1); /* no session's */
    CHECK(sx_tasks_format(t, a, "guest", &g_grid[0][0], ROWS, COLS) == 11);
    CHECK(strncmp(row(1), "  TERM 1", 8) == 0 && strncmp(row(4), "  RTG", 5) == 0);
    CHECK(strncmp(row(7), "  ssh server", 12) == 0 && strncmp(row(10), "  Desktop", 9) == 0);
    CHECK(sx_tasks_format(t, b, "SYSTEM", &g_grid[0][0], ROWS, COLS) == 11);
    CHECK(strncmp(row(1), "  TERM 2", 8) == 0 && strcmp(row(4), "  (none)") == 0);
    CHECK(sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, COLS) == 13);
    CHECK(sx_tasks_format(t, a, NULL, &g_grid[0][0], ROWS, COLS) == -1);
    sx_tasks_destroy(t);
    sx_logins_destroy(l);
}

/* Columns as wide as their longest entry; a long what goes on in more rows under its column,
 * broken at a space, nothing of it lost. */
static void test_tasks_wrap(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    CHECK(sx_tasks_add(t, SX_TASK_SYSTEM, "Desktop", "", "UI thread", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SYSTEM, "SINTRAN core", "", "/tmp/sx-docs-tour-2enpol0a", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SYSTEM, "MCP server", "",
                       "127.0.0.1:36077, MCP over HTTP POST /mcp, one message each", 0) > 0);
    /* name 12 (SINTRAN core), owner 6: the what column starts at 2 + 12 + 1 + 6 + 1 = 22 */
    CHECK(sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &g_grid[0][0], ROWS, 48) > 0);
    char at[49];
    const char *grid = &g_grid[0][0]; /* rows 48 wide here, not COLS */
    int first = -1;
    for (int r = 0; r < ROWS && first < 0; r++)
    {
        first = (strncmp(grid + (r * 48), "  MCP server", 12) == 0) ? r : -1;
    }
    CHECK(first > 0);
    if (first > 0)
    {
        memcpy(at, grid + (first * 48), 48);
        at[48] = '\0';
        CHECK(strncmp(at + 22, "127.0.0.1:36077, MCP over ", 26) == 0);
        memcpy(at, grid + ((first + 1) * 48), 48);
        CHECK(strncmp(at, "                      HTTP POST /mcp, one ", 42) == 0);
        memcpy(at, grid + ((first + 2) * 48), 48);
        CHECK(strncmp(at, "                      message each ", 35) == 0);
        memcpy(at, grid + ((first - 1) * 48), 48);
        CHECK(strncmp(at + 22, "/tmp/sx-docs-tour-2enpol0a", 26) == 0);
    }
    sx_tasks_destroy(t);
}

/* PLAN O4: each row's entry id, every row of a wrapped what too; headings, empty rows and
 * (none) are 0. More rows than 25 are written when the caller gives them. */
static void test_tasks_ids(void)
{
    enum { MANY = 40, BIG = 64 };
    static char grid[BIG][COLS];
    static int ids[BIG];
    SxTasks *t = sx_tasks_create(NULL);
    int first = 0;
    for (int i = 0; i < MANY; i++)
    {
        char name[16];
        (void)snprintf(name, sizeof name, "Part %02d", i);
        const int id = sx_tasks_add(t, SX_TASK_SYSTEM, name, "", "x", 0);
        first = (i == 0) ? id : first;
    }
    const int n = sx_tasks_format_ids(t, SX_TASKS_ALL_SESSIONS, "", &grid[0][0], &ids[0], BIG,
                                      COLS);
    /* 4 headings, 3 (none), 3 empty rows between groups, MANY entries */
    CHECK(n == 4 + 3 + 3 + MANY);
    CHECK(ids[0] == 0 && ids[1] == 0 && ids[2] == 0);
    int named = 0;
    for (int r = 0; r < n; r++)
    {
        if (ids[r] != 0)
        {
            named++;
            CHECK(strncmp(grid[r], "  Part ", 7) == 0);
        }
    }
    CHECK(named == MANY);
    CHECK(ids[n - 1] == first + MANY - 1 && strncmp(grid[n - 1], "  Part 39", 9) == 0);
    sx_tasks_destroy(t);
}

const TestCase tasks_tests[] = {
    {"tasks_ids", test_tasks_ids},
    {"tasks_wrap", test_tasks_wrap},
    {"tasks_empty", test_tasks_empty},
    {"tasks_add_change_remove", test_tasks_add_change_remove},
    {"tasks_limits", test_tasks_limits},
    {"tasks_session", test_tasks_session},
    {NULL, NULL},
};
