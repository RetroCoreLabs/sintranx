/*
 * test_native.c - the native program door into the kernel (native/native.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each test makes a SINTRAN root of its own in /tmp with the user list of the lane-2 pack
 * (SYSTEM, GUEST), runs the kernel on it and removes the whole folder at the end.
 */
#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "core.h"
#include "kernel.h"
#include "native.h"
#include "run.h"
#include "test.h"

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static int write_users(const char *dir)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    FILE *f = fopen(path, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9}]}\n",
                f);
    return fclose(f);
}

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxConsole *c;
    SxSession *s;
} World;

/* A kernel on a fresh root, and one session as user. */
static void world_up(World *w, const char *user)
{
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxnatXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    CHECK(write_users(w->dir) == 0);
    w->k = sx_kernel_start();
    CHECK(w->k != NULL);
    CHECK(sx_core_start(w->k, w->dir) == 0);
    char why[512] = "";
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
    CHECK(sx_runner_set_user(w->r, user, why, sizeof why) == 0);
    w->c = sx_console_create();
    w->s = sx_session_create(w->r, w->c);
    CHECK(w->s != NULL);
}

static void world_down(World *w)
{
    sx_console_close(w->c);
    sx_session_destroy(w->r, w->s);
    sx_console_destroy(w->c);
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* The users come in the order of the root's user list. */
static void test_users(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    char names[4][SX_NATIVE_USER_MAX];
    size_t count = 0;
    char why[256];
    CHECK(sx_native_users(n, names, 4, &count, why, sizeof why) == 0);
    CHECK(count == 2);
    CHECK(strcmp(names[0], "SYSTEM") == 0 && strcmp(names[1], "GUEST") == 0);
    /* Room for one: the count still says two, one name written. */
    CHECK(sx_native_users(n, names, 1, &count, why, sizeof why) == 0 && count == 2);
    sx_native_close(n);
    world_down(&w);
}

/* A file the user made (CREATE-FILE through ndmonlib) is in their listing, with the user as
 * its owner and all letters of the own tier its caller's. */
static void test_own_file(void)
{
    World w;
    world_up(&w, "GUEST");
    char why[256];
    const int made = sx_session_command(w.r, w.s, "CREATE-FILE", "SXNAT:DATA,0", why, sizeof why);
    CHECK(made == 0);
    if (made != 0)
    {
        printf("CREATE-FILE gave %d: %s\n", made, why);
    }
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    SxNativeFile files[8];
    size_t count = 0;
    CHECK(sx_native_files(n, "guest", files, 8, &count, why, sizeof why) == 0);
    bool found = false;
    for (size_t i = 0; i < count; i++)
    {
        found = found || (strcmp(files[i].name_type, "SXNAT:DATA") == 0);
    }
    CHECK(found);
    SxNativeRights rights;
    CHECK(sx_native_file_rights(n, "GUEST", "SXNAT:DATA", &rights, why, sizeof why) == 0);
    CHECK(SDL_strcasecmp(rights.owner, "GUEST") == 0);
    if (SDL_strcasecmp(rights.owner, "GUEST") != 0)
    {
        printf("owner '%s' word %o tier %o why '%s'\n", rights.owner, rights.word, rights.tier,
               why);
    }
    sx_native_close(n);
    world_down(&w);
}

/* Bad arguments and bad names are refused by name, never answered with made-up data. */
static void test_refusals(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    CHECK(sx_native_open(NULL, w.s) == NULL);
    char why[256];
    SxNativeFile files[2];
    size_t count = 7;
    CHECK(sx_native_files(n, "", files, 2, &count, why, sizeof why) != 0);
    CHECK(strstr(why, "empty or too long") != NULL);
    CHECK(sx_native_files(NULL, "GUEST", files, 2, &count, why, sizeof why) != 0);
    SxNativeRights rights;
    CHECK(sx_native_file_rights(n, "GUEST", "NOCOLON", &rights, why, sizeof why) != 0);
    CHECK(strstr(why, "NAME:TYPE") != NULL);
    sx_native_close(n);
    world_down(&w);
}

const TestCase native_tests[] = {
    {"native_users", test_users},
    {"native_own_file", test_own_file},
    {"native_refusals", test_refusals},
    {NULL, NULL},
};
