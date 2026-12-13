/*
 * test_termtool.c - unit tests for the Terminals tool's list (apps/terminals_tool.h): one row a
 * terminal of ndmonlib's list, each field read from ndmonlib's records.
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
#include <sys/stat.h>
#include <unistd.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "kernel.h"
#include "run.h"
#include "sx_files.h"
#include "terminals_tool.h"
#include "users_tool.h"
#include "test.h"

typedef struct
{
    char dir[SX_TEMP_DIR_MAX];
    SxKernel *k;
    SxRunner *r;
} World;

static void world_up(World *w)
{
    char path[SX_TEMP_DIR_MAX + 16];
    char why[512] = "";
    CHECK(sx_temp_dir_make(w->dir, sizeof w->dir, "sxterm") == 0);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":1}]}\n",
                    f);
        CHECK(fclose(f) == 0);
    }
    (void)snprintf(path, sizeof path, "%s/SYSTEM", w->dir);
    CHECK(sx_mkdir(path, 0700) == 0);
    w->k = sx_kernel_start();
    CHECK(sx_core_start(w->k, w->dir) == 0);
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
}

static void world_down(World *w)
{
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    CHECK(sx_tree_remove(w->dir) == 0);
}

/* The row whose number field is number; NULL none. */
static const char *row_of(char rows[][SX_TERMINALS_ROW_MAX], size_t n, const char *number)
{
    const size_t len = strlen(number);
    for (size_t i = 0; i < n; i++)
    {
        if (strncmp(rows[i], number, len) == 0 && rows[i][len] == ' ')
        {
            return rows[i];
        }
    }
    return NULL;
}

/* A network line's room call for the test: a line that can always take text. */
static void line_room(void *ctx, const volatile int *stop)
{
    (void)ctx;
    (void)stop;
}

/* The lane-2 pack's list (ndmonlib's default): 1 first, the TADs 1400B on; a window's session
 * takes 44B, the first free terminal after 1 (run.h sx_session_create), and shows its user,
 * its type (103, sx_session_set_window_type) and its background program. */
static void test_rows(void)
{
    World w;
    world_up(&w);
    static char rows[256][SX_TERMINALS_ROW_MAX];
    const size_t before = sx_terminals_rows(w.r, rows, 256);
    CHECK(before > 10);
    CHECK(strncmp(rows[0], "1B ", 3) == 0);
    CHECK(strstr(rows[0], "console") != NULL);
    const char *tad = row_of(rows, before, "1400B");
    CHECK(tad != NULL && strstr(tad, "TAD") != NULL);
    const char *free44 = row_of(rows, before, "44B");
    CHECK(free44 != NULL && strstr(free44, "free") != NULL && strstr(free44, "SYSTEM") == NULL);

    /* With terminal 1 kept for the console, a window's session takes the first free other. */
    SxConsole *con1 = sx_console_create();
    CHECK(con1 != NULL);
    sx_runner_set_console(w.r, con1);
    SxConsole *con = sx_console_create();
    CHECK(con != NULL);
    SxSession *s = sx_session_create(w.r, con, "SYSTEM", 0);
    CHECK(s != NULL);
    CHECK(sx_session_set_window_type(w.r, s) == 0);
    CHECK(sx_terminals_rows(w.r, rows, 256) == before);
    const char *used = row_of(rows, before, "44B");
    CHECK(used != NULL);
    if (used != NULL)
    {
        CHECK(strstr(used, "SYSTEM") != NULL);
        CHECK(strstr(used, "window") != NULL);
        CHECK(strstr(used, "BAK") != NULL);
        char type[16];
        (void)snprintf(type, sizeof type, " %d", SX_WINDOW_TERMINAL_TYPE);
        CHECK(strstr(used, type) != NULL);
    }
    /* A session at the other end of a network line (sx_session_set_line, run.h
     * sx_runner_terminal_is_line) takes the next free terminal and shows "line". */
    SxConsole *con2 = sx_console_create();
    CHECK(con2 != NULL);
    SxSession *s2 = sx_session_create(w.r, con2, "SYSTEM", 0);
    CHECK(s2 != NULL);
    sx_session_set_line(s2, line_room, NULL);
    CHECK(sx_terminals_rows(w.r, rows, 256) == before);
    size_t lines = 0;
    size_t windows = 0;
    for (size_t i = 0; i < before; i++)
    {
        lines += strstr(rows[i], " line ") != NULL ? 1u : 0u;
        windows += strstr(rows[i], " window ") != NULL ? 1u : 0u;
    }
    CHECK(lines == 1 && windows == 1);
    sx_session_destroy(w.r, s2);
    sx_console_destroy(con2);
    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    CHECK(sx_terminals_rows(NULL, rows, 256) == 0);
    world_down(&w);
    sx_console_destroy(con1); /* after the runner, as main.c does */
}

/* The heading lines up with the rows: the same width. */
static void test_heading(void)
{
    char heading[SX_TERMINALS_ROW_MAX];
    sx_terminals_heading(heading, sizeof heading);
    CHECK(strncmp(heading, "Number", 6) == 0);
    CHECK(strstr(heading, "Mode") != NULL);
    const SxNativeProgram *p = sx_terminals_tool_program();
    CHECK(p != NULL && strcmp(p->name, "Terminals") == 0);
}

/* PLAN J5: the Type set from the window goes through ndmonlib's SET-TERMINAL-TYPE as typed at the @
 * prompt, with what lane 2 printed (nd-lang docs/measurements/set-terminal-type-other-2026-12-09.md):
 * SYSTEM sets a terminal nobody is on (44B = 36 decimal, as the command takes it) and the row shows
 * it; a number that is no terminal (5) gives ILLEGAL PARAMETER; another user gets YOU ARE NOT
 * AUTHORIZED TO DO THIS and the type stays. */
static void test_set_type(void)
{
    World w;
    world_up(&w);
    static char rows[256][SX_TERMINALS_ROW_MAX];
    char why[256] = "";
    SxUsersDoor *sys = sx_users_door_open(w.r, "SYSTEM", 0);
    CHECK(sys != NULL);
    CHECK(sx_terminals_set_type(sys, "44B", "53", why, sizeof why) == 0);
    size_t n = sx_terminals_rows(w.r, rows, 256);
    const char *r44 = row_of(rows, n, "44B");
    CHECK(r44 != NULL && strstr(r44, " 53") != NULL);
    CHECK(sx_terminals_set_type(sys, "5B", "53", why, sizeof why) == -1);
    CHECK(strcmp(why, "ILLEGAL PARAMETER") == 0);
    CHECK(sx_terminals_set_type(sys, "44B", "X", why, sizeof why) == -1);
    CHECK(strcmp(why, "ILLEGAL PARAMETER") == 0);
    CHECK(sx_terminals_set_type(sys, "", "53", why, sizeof why) == -1);
    CHECK(sx_terminals_set_type(sys, "44B", "", why, sizeof why) == -1);
    sx_users_door_close(sys);
    SxUsersDoor *guest = sx_users_door_open(w.r, "GUEST", 0);
    CHECK(guest != NULL);
    CHECK(sx_terminals_set_type(guest, "45B", "53", why, sizeof why) == -1);
    CHECK(strcmp(why, "YOU ARE NOT AUTHORIZED TO DO THIS") == 0);
    n = sx_terminals_rows(w.r, rows, 256);
    const char *r45 = row_of(rows, n, "45B");
    CHECK(r45 != NULL && strstr(r45, "not set") != NULL);
    sx_users_door_close(guest);
    world_down(&w);
}

const TestCase termtool_tests[] = {
    {"set_type", test_set_type},
    {"rows", test_rows},
    {"heading", test_heading},
    {NULL, NULL},
};
