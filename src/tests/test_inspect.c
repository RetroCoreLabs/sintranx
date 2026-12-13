/*
 * test_inspect.c - unit tests for the Inspector (apps/inspector.h): each group's rows read from
 * ndmonlib's records on the kernel thread, the heading and the rows made from one field table,
 * and the MCP text.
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
#include <sys/stat.h>
#include <unistd.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "inspector.h"
#include "kernel.h"
#include "mon_clock.h"
#include "network_tool.h"
#include "run.h"
#include "test.h"
#include "time_tool.h"

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
} World;

static void world_up(World *w)
{
    char path[96];
    char why[512] = "";
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxinsXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n",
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

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static void world_down(World *w)
{
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 8, FTW_DEPTH | FTW_PHYS);
}

/* The group's number by its name; the count when there is none. */
static size_t group_of(const char *name)
{
    size_t g = 0;
    while (g < sx_inspect_group_count() && strcmp(sx_inspect_group_name(g), name) != 0)
    {
        g++;
    }
    return g;
}

/* A row that holds every one of the texts; NULL none. */
static const char *row_with(char rows[][SX_INSPECT_ROW_MAX], size_t n, const char *a,
                            const char *b)
{
    for (size_t i = 0; i < n; i++)
    {
        if (strstr(rows[i], a) != NULL && (b == NULL || strstr(rows[i], b) != NULL))
        {
            return rows[i];
        }
    }
    return NULL;
}

/* The groups of inspector.h, in that order; each has a heading. */
static void test_groups(void)
{
    static const char *const WANT[] = {"Sessions",     "Programs",   "Terminals", "TADs",
                                       "Open files",   "Reservations", "XMSG ports", "Tasks",
                                       "Kernel"};
    CHECK(sx_inspect_group_count() == sizeof WANT / sizeof WANT[0]);
    for (size_t i = 0; i < sizeof WANT / sizeof WANT[0]; i++)
    {
        CHECK(sx_inspect_group_name(i) != NULL && strcmp(sx_inspect_group_name(i), WANT[i]) == 0);
        char head[SX_INSPECT_ROW_MAX];
        sx_inspect_heading(i, head, sizeof head);
        CHECK(head[0] != '\0');
    }
    CHECK(sx_inspect_group_name(sx_inspect_group_count()) == NULL);
    char head[SX_INSPECT_ROW_MAX] = "x";
    sx_inspect_heading(99, head, sizeof head);
    CHECK(head[0] == '\0');
    const SxNativeProgram *p = sx_inspector_program();
    CHECK(p != NULL && strcmp(p->name, "Inspector") == 0);
}

/* A terminal window's session shows in Sessions with its terminal (44B, the first free after 1,
 * run.h sx_session_create), its user and its background program; Terminals lists 1B and the
 * first TAD 1400B; TADs lists 1400B. */
static void test_rows(void)
{
    World w;
    world_up(&w);
    static char rows[256][SX_INSPECT_ROW_MAX];
    SxConsole *con1 = sx_console_create();
    CHECK(con1 != NULL);
    sx_runner_set_console(w.r, con1);
    SxConsole *con = sx_console_create();
    CHECK(con != NULL);
    SxSession *s = sx_session_create(w.r, con, "SYSTEM", 0);
    CHECK(s != NULL);

    size_t n = sx_inspect_rows(w.r, group_of("Sessions"), rows, 256);
    CHECK(n >= 1);
    const char *row = row_with(rows, n, "44B", "SYSTEM");
    CHECK(row != NULL && strstr(row, "yes") != NULL && strstr(row, "BAK") != NULL);

    n = sx_inspect_rows(w.r, group_of("Terminals"), rows, 256);
    CHECK(n > 10);
    CHECK(strncmp(rows[0], "1B ", 3) == 0);
    row = row_with(rows, n, "1400B", NULL);
    CHECK(row != NULL && strstr(row, "yes") != NULL); /* a TAD */

    n = sx_inspect_rows(w.r, group_of("TADs"), rows, 256);
    CHECK(n >= 1 && strncmp(rows[0], "1400B ", 6) == 0);

    CHECK(sx_inspect_rows(NULL, 0, rows, 256) == 0);
    CHECK(sx_inspect_rows(w.r, 99, rows, 256) == 0);

    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    n = sx_inspect_rows(w.r, group_of("Sessions"), rows, 256);
    CHECK(row_with(rows, n, "44B", "SYSTEM") == NULL); /* gone with its session */
    world_down(&w);
    sx_console_destroy(con1);
}

/* The MCP text: a group by its name (case not counted), all groups for none, and a name that is
 * no group refused with the list. */
static void test_text(void)
{
    World w;
    world_up(&w);
    static char text[65536];
    CHECK(sx_inspect_text(w.r, "terminals", text, sizeof text) == 0);
    CHECK(strncmp(text, "Terminals\nNumber", 16) == 0);
    CHECK(strstr(text, "\n1B ") != NULL);
    CHECK(strstr(text, "Sessions") == NULL);
    CHECK(sx_inspect_text(w.r, "", text, sizeof text) == 0);
    for (size_t g = 0; g < sx_inspect_group_count(); g++)
    {
        CHECK(strstr(text, sx_inspect_group_name(g)) != NULL);
    }
    CHECK(strstr(text, "Reservations\nDevice") != NULL);
    CHECK(sx_inspect_text(w.r, "Nothing", text, sizeof text) == -1);
    CHECK(strstr(text, "no group is called Nothing") != NULL && strstr(text, "XMSG ports") != NULL);
    world_down(&w);
}

/* sintranx's own records (PLAN O10): the task list given with sx_inspect_set_tasks is the group
 * Tasks, a row an entry; Kernel is one row with the kernel's calls run, which grows. */
static void test_own_records(void)
{
    World w;
    world_up(&w);
    static char rows[64][SX_INSPECT_ROW_MAX];
    SxTasks *t = sx_tasks_create(NULL);
    CHECK(t != NULL);
    CHECK(sx_tasks_add(t, SX_TASK_SYSTEM, "Kernel", "", "MON call queue", 0) > 0);
    CHECK(sx_tasks_add(t, SX_TASK_SERVICE, "COSMOS", "SYSTEM", "stopped", 0) > 0);
    sx_inspect_set_tasks(t);
    size_t n = sx_inspect_rows(w.r, group_of("Tasks"), rows, 64);
    CHECK(n == 2);
    CHECK(row_with(rows, n, "system", "MON call queue") != NULL);
    CHECK(row_with(rows, n, "service", "COSMOS") != NULL);

    n = sx_inspect_rows(w.r, group_of("Kernel"), rows, 64);
    CHECK(n == 1);
    unsigned long first = strtoul(rows[0], NULL, 10);
    n = sx_inspect_rows(w.r, group_of("Kernel"), rows, 64);
    CHECK(n == 1 && strtoul(rows[0], NULL, 10) > first); /* the read itself is a call */

    sx_inspect_set_tasks(NULL);
    CHECK(sx_inspect_rows(w.r, group_of("Tasks"), rows, 64) == 0);
    sx_tasks_destroy(t);
    world_down(&w);
}

static void link_words(void *ctx, char *out, size_t n)
{
    (void)ctx;
    (void)snprintf(out, n, "Link: listens on 127.0.0.1 port 1362\nState: running");
}

/* The Network window (network_tool.h, PLAN J2): with no settings file the system number is the
 * default 900 (core.c), no name, XMSG's state, the host's link lines after the system lines, then
 * XROUT's (empty) tables. */
static void test_network(void)
{
    World w;
    world_up(&w);
    const SxNetworkHost h = {w.r, link_words, NULL, NULL, NULL};
    static char text[8192];
    CHECK(sx_network_text(&h, text, sizeof text) == 0);
    CHECK(strncmp(text, "System number: 900\nSystem name:   none\nXMSG:          ", 54) == 0);
    const char *link = strstr(text, "\n\nLink: listens on 127.0.0.1 port 1362\nState: running\n");
    const char *remotes = strstr(text, "Remote systems (XROUT):\n  none\nRoutes (XROUT):\n  none\n");
    CHECK(link != NULL && remotes != NULL && link < remotes);
    const SxNetworkHost bare = {w.r, NULL, NULL, NULL, NULL};
    CHECK(sx_network_text(&bare, text, sizeof text) == 0);
    CHECK(strstr(text, "No link code in this build.") != NULL);
    /* no service manager given: the file server's line says so (PLAN J2) */
    CHECK(strstr(text, "\nCOSMOS file server: no service manager\n") != NULL);
    const SxNetworkHost none = {NULL, NULL, NULL, NULL, NULL};
    CHECK(sx_network_text(&none, text, sizeof text) == -1);
    const SxNativeProgram *p = sx_network_tool_program();
    CHECK(p != NULL && strcmp(p->name, "Network") == 0);
    world_down(&w);
}

/* The whole of a file under the root, or "" when it cannot be read. */
static const char *root_file(const char *root, const char *name)
{
    static char text[2048];
    char path[256];
    (void)snprintf(path, sizeof path, "%s/%s", root, name);
    text[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (f != NULL)
    {
        const size_t n = fread(text, 1, sizeof text - 1u, f);
        text[n] = '\0';
        (void)fclose(f);
    }
    return text;
}

/* PLAN J2: the Network window's Add system and Add route write XMSG-COMMAND lines into the
 * start-up job (network_tool.h sx_network_startup_add), made the first time, each line once, and
 * the initial commands that run the job added once; lines already in initial-commands.txt kept. */
static void test_network_startup(void)
{
    World w;
    world_up(&w);
    char why[256];
    char path[128];
    (void)snprintf(path, sizeof path, "%s/SINTRANX", w.dir);
    (void)sx_mkdir(path, 0700); /* the core may have made it */
    (void)snprintf(path, sizeof path, "%s/SINTRANX/initial-commands.txt", w.dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("SET-AVAILABLE\nBATCH", f); /* no line end after the last line */
        CHECK(fclose(f) == 0);
    }
    CHECK(sx_network_startup_add(w.dir, 900, "DEFINE-REMOTE-NAME,,LANE2,100", why, sizeof why) == 0);
    CHECK(strstr(why, "next start") != NULL);
    CHECK(sx_network_startup_add(w.dir, 900, "DEFINE-REMOTE-NAME,,LANEB,200", why, sizeof why) == 0);
    CHECK(sx_network_startup_add(w.dir, 900, "DEFINE-SYSTEM-ROUTE,,LANEB,LANE2", why,
                                 sizeof why) == 0);
    CHECK(sx_network_startup_add(w.dir, 900, "DEFINE-REMOTE-NAME,,LANE2,100", why, sizeof why) == 1);
    CHECK(strcmp(root_file(w.dir, SX_NETWORK_STARTUP_MODE),
                 "@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,900\r\nDEFINE-REMOTE-NAME,,LANE2,100\r\n"
                 "DEFINE-REMOTE-NAME,,LANEB,200\r\nDEFINE-SYSTEM-ROUTE,,LANEB,LANE2\r\nEXIT\r\n") ==
          0);
    CHECK(strcmp(root_file(w.dir, SX_NETWORK_STARTUP_BATC),
                 "@ENTER SYSTEM,,,\r@MODE (SYSTEM)XMSG-STARTEX:MODE,,\r\033\033") == 0);
    CHECK(strcmp(root_file(w.dir, SX_NETWORK_STARTUP_OUTPUT), "") == 0);
    (void)snprintf(path, sizeof path, "%s/%s", w.dir, SX_NETWORK_STARTUP_OUTPUT);
    CHECK(access(path, F_OK) == 0);
    /* BATCH was there already: only the other two are added, once */
    CHECK(strcmp(root_file(w.dir, "SINTRANX/initial-commands.txt"),
                 "SET-AVAILABLE\nBATCH\nSET-ERROR-DEVICE 1\n" SX_NETWORK_STARTUP_APPEND "\n") == 0);
    /* PLAN J2: taking lines back out by their beginning; the rest of the job stays */
    CHECK(sx_network_startup_remove(w.dir, "DEFINE-SYSTEM-ROUTE,,LANEB,", why, sizeof why) == 0);
    CHECK(strstr(why, "next start") != NULL);
    CHECK(sx_network_startup_remove(w.dir, "DEFINE-REMOTE-NAME,,LANEB,", why, sizeof why) == 0);
    CHECK(sx_network_startup_remove(w.dir, "DEFINE-REMOTE-NAME,,LANEB,", why, sizeof why) == 1);
    CHECK(sx_network_startup_remove(w.dir, "DEFINE-REMOTE-NAME,,LANE,", why, sizeof why) == 1);
    CHECK(sx_network_startup_remove(w.dir, "DEFINE-LOCAL-SYSTEM,", why, sizeof why) == -1);
    CHECK(sx_network_startup_remove(w.dir, "EXIT", why, sizeof why) == -1);
    CHECK(strcmp(root_file(w.dir, SX_NETWORK_STARTUP_MODE),
                 "@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,900\r\nDEFINE-REMOTE-NAME,,LANE2,100\r\n"
                 "EXIT\r\n") == 0);
    CHECK(strcmp(root_file(w.dir, "SINTRANX/initial-commands.txt"),
                 "SET-AVAILABLE\nBATCH\nSET-ERROR-DEVICE 1\n" SX_NETWORK_STARTUP_APPEND "\n") == 0);
    /* a mode file with no EXIT line is not changed */
    (void)snprintf(path, sizeof path, "%s/%s", w.dir, SX_NETWORK_STARTUP_MODE);
    f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("@XMSG-COMMAND\r\n", f);
        CHECK(fclose(f) == 0);
    }
    CHECK(sx_network_startup_add(w.dir, 900, "DEFINE-REMOTE-NAME,,X,1", why, sizeof why) == -1);
    CHECK(strstr(why, "no EXIT line") != NULL);
    CHECK(strcmp(root_file(w.dir, SX_NETWORK_STARTUP_MODE), "@XMSG-COMMAND\r\n") == 0);
    CHECK(sx_network_startup_add(w.dir, 900, "", why, sizeof why) == -1);
    world_down(&w);
}

/* PLAN O10: a record's box lines come from its row by the field widths (inspector.h
 * sx_inspect_box): "Field: value", spaces after a value taken off, the last field to the end. */
static void test_inspect_box(void)
{
    size_t g = 0;
    while (g < sx_inspect_group_count() && strcmp(sx_inspect_group_name(g), "Terminals") != 0)
    {
        g++;
    }
    CHECK(g < sx_inspect_group_count());
    char row[SX_INSPECT_ROW_MAX];
    (void)snprintf(row, sizeof row, "%-7s %-8s %-3s %s", "39", "17B", "no", "93 TDV 2200");
    static char lines[8][SX_INSPECT_ROW_MAX];
    CHECK(sx_inspect_box(g, row, lines, 8) == 4);
    CHECK(strcmp(lines[0], "Number: 39") == 0);
    CHECK(strcmp(lines[1], "Mode: 17B") == 0);
    CHECK(strcmp(lines[2], "TAD: no") == 0);
    CHECK(strcmp(lines[3], "Type: 93 TDV 2200") == 0);
    /* a short row: the fields past its end are empty */
    CHECK(sx_inspect_box(g, "40", lines, 8) == 4);
    CHECK(strcmp(lines[0], "Number: 40") == 0);
    CHECK(strcmp(lines[3], "Type: ") == 0);
    CHECK(sx_inspect_box(g, row, lines, 2) == 2);
    CHECK(sx_inspect_box(sx_inspect_group_count(), row, lines, 8) == 0);
}

/* PLAN J5: Time & date's Set clock and Use host clock (time_tool.h sx_time_set, sx_time_use_host)
 * through ndmonlib's mon_clock_set; each answer of the call is a plain sentence. */
static void test_time_set(void)
{
    World w;
    world_up(&w);
    char why[160];
    static char rows[16][SX_TIME_ROW_MAX];
    CHECK(sx_time_set(w.r, "1990-05-01 12.30", why, sizeof why) == MON_CLOCK_SET_DONE);
    CHECK(strcmp(why, "The clock is set to 1990-05-01 12.30.00. It runs on from there.") == 0);
    CHECK(sx_time_rows(w.r, rows, 16) == 5);
    CHECK(strncmp(rows[0], "SINTRAN date: 1990-05-01  time 12.30.", 37) == 0);
    CHECK(strncmp(rows[3], "Clock:        set by hand", 25) == 0);
    /* days 29-31 by the month's length (ndmonlib BUGS M126, MNTH1): 31 April is refused */
    CHECK(sx_time_set(w.r, "1990-04-31 12.30", why, sizeof why) == MON_CLOCK_SET_OUT_OF_RANGE);
    CHECK(strncmp(why, "SINTRAN can't take that: year 1982-2000, month 1-12, a day the month has", 72) == 0);
    CHECK(sx_time_set(w.r, "1990-05-01 24.00", why, sizeof why) == MON_CLOCK_SET_NOT_CARVED);
    CHECK(strcmp(why, "This time can't be set yet: hour 24 is not supported.") == 0);
    CHECK(sx_time_set(w.r, "2001-01-01 00.00", why, sizeof why) == MON_CLOCK_SET_OUT_OF_RANGE);
    CHECK(strncmp(why, "SINTRAN can't take that: year 1982-2000", 39) == 0);
    CHECK(sx_time_set(w.r, "1990-05-01", why, sizeof why) == -3);
    CHECK(strncmp(why, "Type the date and time as YYYY-MM-DD HH.MM", 42) == 0);
    /* the refused ones left the clock where it was set */
    CHECK(sx_time_rows(w.r, rows, 16) == 5);
    CHECK(strncmp(rows[0], "SINTRAN date: 1990-05-01  time 12.3", 35) == 0);
    CHECK(sx_time_set(w.r, "1990-05-31 12.30", why, sizeof why) == MON_CLOCK_SET_DONE);
    CHECK(sx_time_rows(w.r, rows, 16) == 5);
    CHECK(strncmp(rows[0], "SINTRAN date: 1990-05-31", 24) == 0);
    CHECK(sx_time_use_host(w.r, why, sizeof why) == 0);
    CHECK(strcmp(why, "The clock is the host's again.") == 0);
    CHECK(sx_time_rows(w.r, rows, 16) == 5);
    CHECK(strcmp(rows[3], "Clock:        the host's clock") == 0);
    world_down(&w);
}

/* The Time & date window (time_tool.h, PLAN J5): with the clock pinned to 1990-01-01 12:00:00
 * UTC (mon_clock.h MON_CLOCK_PINNED_EPOCH_DEFAULT), SINTRAN's date is that instant as it is (the
 * pinned instant is SINTRAN's date already), the rule says 30 years, the clock says pinned. */
static void test_time(void)
{
    World w;
    world_up(&w);
    mon_clock_set_deterministic(MON_CLOCK_PINNED_EPOCH_DEFAULT);
    static char rows[16][SX_TIME_ROW_MAX];
    const size_t n = sx_time_rows(w.r, rows, 16);
    mon_clock_clear_deterministic();
    CHECK(n == 5);
    CHECK(strcmp(rows[0], "SINTRAN date: 1990-01-01  time 12.00.00") == 0);
    CHECK(strncmp(rows[1], "Host date:    ", 14) == 0);
    CHECK(strcmp(rows[2], "Date rule:    the host's date 30 years back, fixed") == 0);
    CHECK(strcmp(rows[3], "Clock:        pinned to a fixed instant") == 0);
    CHECK(strncmp(rows[4], "Up for:       ", 14) == 0);
    CHECK(sx_time_rows(NULL, rows, 16) == 0);
    const SxNativeProgram *p = sx_time_tool_program();
    CHECK(p != NULL && strcmp(p->name, "Time & date") == 0);
    world_down(&w);
}

const TestCase inspect_tests[] = {
    {"time", test_time},
    {"groups", test_groups},
    {"rows", test_rows},
    {"text", test_text},
    {"own_records", test_own_records},
    {"network", test_network},
    {"network_startup", test_network_startup},
    {"time_set", test_time_set},
    {"inspect_box", test_inspect_box},
    {NULL, NULL},
};
