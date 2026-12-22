/*
 * test_usertool.c - unit tests for the Users tool's actions and list (apps/users_tool.h): every
 * action goes through ndmonlib's command, as typed at the @ prompt, and shows what ndmonlib
 * printed.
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
#include "core.h"
#include "kernel.h"
#include "run.h"
#include "sx_files.h"
#include "test.h"
#include "users_tool.h"

typedef struct
{
    char dir[SX_TEMP_DIR_MAX];
    SxKernel *k;
    SxRunner *r;
} World;

/* A root with SYSTEM (slot 0, 100 pages reserved, 3 used) and GUEST (slot 9, no page counts),
 * and 500 pages not yet given to any user. */
static void world_up(World *w)
{
    char path[SX_TEMP_DIR_MAX + 64];
    char why[512] = "";
    CHECK(sx_temp_dir_make(w->dir, sizeof w->dir, "sxusr") == 0);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"ndfs.directory_pages_unreserved\":500,\"users\":["
                    "{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0,"
                    "\"ndfs.pages_reserved\":100,\"ndfs.pages_used\":3},"
                    "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9,"
                    "\"ndfs.password\":4660}]}\n",
                    f);
        CHECK(fclose(f) == 0);
    }
    static const char *const USERS[] = {"SYSTEM", "GUEST"};
    for (int i = 0; i < 2; i++)
    {
        (void)snprintf(path, sizeof path, "%s/%s", w->dir, USERS[i]);
        CHECK(sx_mkdir(path, 0700) == 0);
    }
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
    (void)sx_tree_remove(w->dir);
}

/* The row of a user; NULL when the list has none. */
static const char *row_of(char rows[][SX_USERS_ROW_MAX], size_t n, const char *name)
{
    for (size_t i = 0; i < n; i++)
    {
        char got[32];
        sx_users_row_name(rows[i], got, sizeof got);
        if (strcmp(got, name) == 0)
        {
            return rows[i];
        }
    }
    return NULL;
}

static void users_file(const World *w, char *out, size_t n)
{
    char path[SX_TEMP_DIR_MAX + 64];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f != NULL)
    {
        const size_t got = fread(out, 1, n - 1, f);
        out[got] = '\0';
        (void)fclose(f);
    }
}

/* The list: slot order, pages reserved and used, "not set" where the user file has no number. */
static void test_rows(void)
{
    World w;
    world_up(&w);
    SxUsersDoor *d = sx_users_door_open(w.r, "SYSTEM", 0);
    CHECK(d != NULL);
    char rows[8][SX_USERS_ROW_MAX];
    CHECK(sx_users_rows(d, rows, 8) == 2);
    char name[32];
    sx_users_row_name(rows[0], name, sizeof name);
    CHECK(strcmp(name, "SYSTEM") == 0);
    sx_users_row_name(rows[1], name, sizeof name);
    CHECK(strcmp(name, "GUEST") == 0);
    /* Name in 16, reserved in 14, used in 10 (users_tool.c rows_call), under their headings */
    CHECK(strcmp(rows[0], "SYSTEM                      100          3") == 0);
    CHECK(strcmp(rows[1], "GUEST                   not set    not set") == 0);
    CHECK(sx_users_rows(d, rows, 1) == 1); /* room for one */
    sx_users_door_close(d);
    world_down(&w);
}

/* Create, give space, delete: each through ndmonlib's command; its refusals shown as printed. */
static void test_actions(void)
{
    World w;
    world_up(&w);
    SxUsersDoor *d = sx_users_door_open(w.r, "SYSTEM", 0);
    CHECK(d != NULL);
    char why[512];
    char rows[8][SX_USERS_ROW_MAX];
    char text[4096];
    struct stat st;
    char folder[SX_TEMP_DIR_MAX + 64];
    (void)snprintf(folder, sizeof folder, "%s/SXNEW", w.dir);

    /* CREATE-USER: the entry and the folder; lower case typed is taken as capitals. */
    CHECK(sx_users_act(d, SX_USERS_CREATE, "sxnew", "", false, why, sizeof why) == 0);
    CHECK(strstr(why, "SXNEW") != NULL);
    users_file(&w, text, sizeof text);
    CHECK(strstr(text, "\"SXNEW\"") != NULL);
    CHECK(stat(folder, &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(sx_users_rows(d, rows, 8) == 3 && row_of(rows, 3, "SXNEW") != NULL);
    /* Again: ndmonlib's text, as it printed it. */
    CHECK(sx_users_act(d, SX_USERS_CREATE, "SXNEW", "", false, why, sizeof why) == -1);
    CHECK(strstr(why, "USER ALREADY EXISTS") != NULL);
    /* A character SINTRAN refuses. */
    CHECK(sx_users_act(d, SX_USERS_CREATE, "SX_X", "", false, why, sizeof why) == -1);
    CHECK(strstr(why, "ILLEGAL CHARACTER") != NULL);

    /* GIVE-USER-SPACE: the pages are added to the user's reserve. */
    CHECK(sx_users_act(d, SX_USERS_GIVE, "SXNEW", "10", false, why, sizeof why) == 0);
    CHECK(sx_users_rows(d, rows, 8) == 3);
    const char *row = row_of(rows, 3, "SXNEW");
    CHECK(row != NULL && strstr(row, " 10 ") != NULL);
    CHECK(sx_users_act(d, SX_USERS_GIVE, "SXNEW", "TEN", false, why, sizeof why) == -1);
    CHECK(strstr(why, "DECIMAL") != NULL);
    CHECK(sx_users_act(d, SX_USERS_GIVE, "SXNEW", "1000", false, why, sizeof why) == -1);
    CHECK(why[0] != '\0');
    CHECK(sx_users_act(d, SX_USERS_GIVE, "SXNEW", "", false, why, sizeof why) == -1);
    CHECK(why[0] != '\0'); /* no pages typed: nothing run */
    /* The directory's pool: 500 at the start (world_up), 10 given to SXNEW. */
    char dir[96];
    sx_users_directory_line(d, dir, sizeof dir);
    CHECK(strcmp(dir, "Free pages of the directory: 490") == 0);

    /* TAKE-USER-SPACE: the pages go back from the user's reserve to the directory. */
    CHECK(sx_users_act(d, SX_USERS_TAKE, "SXNEW", "4", false, why, sizeof why) == 0);
    CHECK(strstr(why, "4 pages were taken from user SXNEW") != NULL);
    CHECK(sx_users_rows(d, rows, 8) == 3);
    row = row_of(rows, 3, "SXNEW");
    CHECK(row != NULL && strstr(row, " 6 ") != NULL);
    sx_users_directory_line(d, dir, sizeof dir);
    CHECK(strcmp(dir, "Free pages of the directory: 494") == 0);
    CHECK(sx_users_act(d, SX_USERS_TAKE, "SXNEW", "", false, why, sizeof why) == -1);
    CHECK(sx_users_act(d, SX_USERS_TAKE, "SXNEW", "1,2", false, why, sizeof why) == -1);

    /* DELETE-USER: asked first, naming the user; nothing done until it is answered. */
    CHECK(sx_users_act(d, SX_USERS_DELETE, "SXNEW", "", false, why, sizeof why) ==
          SX_USERS_ASK);
    CHECK(strstr(why, "SXNEW") != NULL);
    users_file(&w, text, sizeof text);
    CHECK(strstr(text, "\"SXNEW\"") != NULL);
    CHECK(sx_users_act(d, SX_USERS_DELETE, "SXNEW", "", true, why, sizeof why) == 0);
    users_file(&w, text, sizeof text);
    CHECK(strstr(text, "\"SXNEW\"") == NULL && strstr(text, "\"GUEST\"") != NULL);
    CHECK(stat(folder, &st) != 0);
    CHECK(sx_users_rows(d, rows, 8) == 2);
    CHECK(sx_users_act(d, SX_USERS_DELETE, "NOSUCHU", "", true, why, sizeof why) == -1);
    CHECK(strstr(why, "NO SUCH USER") != NULL);

    /* CLEAR-PASSWORD (PLAN J3): asked first, naming the user; then GUEST's password word goes
     * (world_up gave it 4660). An unknown name: ndmonlib's text, as lane 2 printed it. */
    CHECK(sx_users_act(d, SX_USERS_CLEAR, "GUEST", "", false, why, sizeof why) == SX_USERS_ASK);
    CHECK(strstr(why, "GUEST") != NULL && strstr(why, "CHANGE-PASSWORD") != NULL);
    users_file(&w, text, sizeof text);
    CHECK(strstr(text, "4660") != NULL);
    CHECK(sx_users_act(d, SX_USERS_CLEAR, "GUEST", "", true, why, sizeof why) == 0);
    CHECK(strstr(why, "password of GUEST is cleared") != NULL);
    users_file(&w, text, sizeof text);
    /* BUGS S122: the password word's key is looked for, not the digits 4660: SYSTEM's
     * ndfs.last_entered (the log-in time as an ND date word) held 31402466xx at 05:49 on the CI
     * runner. The file text is printed when the check fails. */
    const bool cleared =
        strstr(text, "\"ndfs.password\"") == NULL && strstr(text, "\"GUEST\"") != NULL;
    if (!cleared)
    {
        (void)fprintf(stderr, "USERS.JSON after CLEAR-PASSWORD GUEST:\n%s\n", text);
    }
    CHECK(cleared);
    CHECK(sx_users_act(d, SX_USERS_CLEAR, "NOSUCHU", "", true, why, sizeof why) == -1);
    CHECK(strstr(why, "NO SUCH USER NAME IN MAIN DIRECTORY") != NULL);

    /* What the field holds is checked before a command line is made of it. */
    CHECK(sx_users_act(d, SX_USERS_CREATE, "", "", false, why, sizeof why) == -1);
    CHECK(why[0] != '\0');
    CHECK(sx_users_act(d, SX_USERS_CREATE, "A,B", "", false, why, sizeof why) == -1);
    CHECK(sx_users_act(d, SX_USERS_GIVE, "GUEST", "1,2", false, why, sizeof why) == -1);
    CHECK(sx_users_rows(d, rows, 8) == 2);
    sx_users_door_close(d);
    world_down(&w);
}

/* Another user than SYSTEM: ndmonlib refuses, and the tool shows its text. */
static void test_not_system(void)
{
    World w;
    world_up(&w);
    SxUsersDoor *d = sx_users_door_open(w.r, "GUEST", 0);
    CHECK(d != NULL);
    char why[512];
    CHECK(sx_users_act(d, SX_USERS_CREATE, "SXNEW", "", false, why, sizeof why) == -1);
    CHECK(strstr(why, "NOT AUTHORIZED") != NULL);
    CHECK(sx_users_act(d, SX_USERS_DELETE, "SYSTEM", "", true, why, sizeof why) == -1);
    CHECK(strstr(why, "NOT AUTHORIZED") != NULL);
    CHECK(sx_users_act(d, SX_USERS_CLEAR, "SYSTEM", "", true, why, sizeof why) == -1);
    CHECK(strstr(why, "YOU ARE NOT AUTHORIZED TO DO THIS") != NULL); /* lane 2, the same text */
    sx_users_door_close(d);
    world_down(&w);
}

/* The tool changes the whole system: its row is marked system, so its window wears the band. */
static void test_program_row(void)
{
    const SxNativeProgram *p = sx_users_tool_program();
    CHECK(p != NULL && p->system && strcmp(p->name, "Users") == 0);
    CHECK(sx_users_door_open(NULL, "SYSTEM", 0) == NULL);
    sx_users_door_close(NULL);
}

const TestCase usertool_tests[] = {
    {"rows", test_rows},
    {"actions", test_actions},
    {"not_system", test_not_system},
    {"program_row", test_program_row},
    {NULL, NULL},
};
