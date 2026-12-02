/*
 * test_admin.c - unit tests for the group ADMIN (session/admin.h).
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

#include "admin.h"
#include "core.h"
#include "kernel.h"
#include "mon_file_table.h"
#include "test.h"

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
} World;

/* A file in SYSTEM's folder. */
static void put(const World *w, const char *name, const char *text)
{
    char path[128];
    (void)snprintf(path, sizeof path, "%s/%s", w->dir, name);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void world_up(World *w)
{
    char path[64];
    char why[512] = "";
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxadmXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    put(w, "USERS.JSON",
        "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0,"
        "\"ndfs.friends\":\"PAL=RWA\"},"
        "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":1},"
        "{\"name\":\"PAL\",\"directory_index\":0,\"user_index\":2}]}\n");
    static const char *const USERS[] = {"SYSTEM", "GUEST", "PAL"};
    for (int i = 0; i < 3; i++)
    {
        (void)snprintf(path, sizeof path, "%s/%s", w->dir, USERS[i]);
        CHECK(mkdir(path, 0700) == 0);
    }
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

/* SYSTEM is in the group; is GUEST? */
static bool guest(World *w)
{
    CHECK(sx_admin(w->r, "SYSTEM") && sx_admin(w->r, "system"));
    return sx_admin(w->r, "GUEST");
}

/* No file, the second member, and everything that makes the file refused. */
static void test_admin_file(void)
{
    World w;
    world_up(&w);
    CHECK(!guest(&w)); /* no file */
    CHECK(!sx_admin(NULL, "SYSTEM") && !sx_admin(w.r, "") && !sx_admin(w.r, NULL));
    CHECK(!sx_admin(w.r, "RT") && !sx_admin(w.r, "NOBODY"));
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\r\n");
    CHECK(!guest(&w)); /* the default rights let SYSTEM's friend write it */
    put(&w, "SYSTEM/GROUPS.SXGR.xat", "{\"rights\": 1055}\n"); /* public R, friend none, own all */
    CHECK(guest(&w));
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM\r\n");
    CHECK(!guest(&w));
    /* The second member; read at each question; parity bits left out. */
    put(&w, "SYSTEM/GROUPS.SXGR", "admin=SYSTEM,Guest\n\n");
    CHECK(guest(&w) && sx_admin(w.r, "guest") && !sx_admin(w.r, "PAL"));
    put(&w, "SYSTEM/GROUPS.SXGR", "\xc1\x44MIN=GUEST\x8d\n"); /* SYSTEM is in it all the same */
    CHECK(guest(&w));
    static const char *const BAD[] = {"ADMIN=SYSTEM,GUEST,NOBODY\n",
                                      "ADMIN=SYSTEM,GUEST\nADMIN=PAL\n",
                                      "ADMIN=GUEST\nX=Y\n",
                                      "ADMIN=GUEST,\n",
                                      "ADMIN=GUEST, PAL\n",
                                      "OTHER=GUEST\n",
                                      "ADMIN=\n",
                                      "ADMIN=GUEST\x01\n"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        put(&w, "SYSTEM/GROUPS.SXGR", BAD[i]);
        CHECK(!guest(&w));
    }
    /* Who may change the file: nobody but SYSTEM. */
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\n");
    CHECK(guest(&w));
    static const char *const WORDS[] = {"1119", "1183", "3103", "5151"}; /* friend W, friend A,
                                                                          * public W, public A */
    for (size_t i = 0; i < sizeof WORDS / sizeof WORDS[0]; i++)
    {
        char xat[64];
        (void)snprintf(xat, sizeof xat, "{\"rights\": %s}\n", WORDS[i]);
        put(&w, "SYSTEM/GROUPS.SXGR.xat", xat);
        CHECK(!guest(&w));
    }
    world_down(&w);
}

/* On the kernel thread, as the session's user: the code of an open for reading. */
static int open_call(void *arg)
{
    const int rc = mon_file_open(arg, "DATA", 1); /* 1: sequential read */
    if (rc > 0)
    {
        (void)mon_file_close(rc);
    }
    return rc;
}

/* The group gives no file access: a file that SYSTEM alone may read is refused 111B. */
static void test_admin_no_file_access(void)
{
    World w;
    world_up(&w);
    put(&w, "SYSTEM/GROUPS.SXGR", "ADMIN=SYSTEM,GUEST\n");
    put(&w, "SYSTEM/GROUPS.SXGR.xat", "{\"rights\": 1055}\n");
    put(&w, "SYSTEM/OWN.DATA", "X");
    put(&w, "SYSTEM/OWN.DATA.xat", "{\"rights\": 31}\n"); /* own RWACD, no friends, no public */
    CHECK(guest(&w));
    SxConsole *con = sx_console_create();
    SxSession *s = sx_session_create(w.r, con, "GUEST", 0);
    CHECK(s != NULL);
    int rc = 0;
    char spec[] = "(SYSTEM)OWN";
    CHECK(sx_session_kernel_call(w.r, s, open_call, spec, &rc) == 0);
    CHECK(rc == MON_OPEN_NO_RIGHT_BASE - 0111);
    if (rc != MON_OPEN_NO_RIGHT_BASE - 0111)
    {
        printf("open gave %d\n", rc);
    }
    sx_session_destroy(w.r, s);
    sx_console_destroy(con);
    world_down(&w);
}

const TestCase admin_tests[] = {
    {"admin_file", test_admin_file},
    {"admin_no_file_access", test_admin_no_file_access},
    {NULL, NULL},
};
