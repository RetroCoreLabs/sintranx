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
#define _XOPEN_SOURCE 700 /* mkdtemp, setenv */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core.h"
#include "mon_config.h"
#include "mon_session.h"
#include "mon_xmsg.h"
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
    /* A root this test makes and removes: never a folder it did not make (BUGS S31). */
    char dir[] = "/tmp/sxcoreXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    CHECK(sx_core_start(k, "/other") == -1); /* one core only */
    int res = -1;
    CHECK(sx_kernel_call(k, read_root, NULL, &res) == 0 && res == 0);
    CHECK(strcmp(g_root_seen, dir) == 0);
    CHECK(sx_core_stop(k) == 0);
    CHECK(sx_core_stop(k) == -1);
    sx_kernel_stop(k);
    CHECK(sx_core_start(NULL, NULL) == -1);
    char cmd[64];
    (void)snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

/* Runs on the kernel thread: is XMSG started, and how often? */
static int read_xmsg(void *arg)
{
    (void)arg;
    return mon_xmsg_system() != NULL ? (int)mon_xmsg_system_starts() : 0;
}

/* XMSG runs from the core's start, started once (XFDUM's X is 1 on lane 2, nd-lang probe MONXA),
 * and the core's stop ends it (ndmonlib mon_shutdown). */
static void test_core_starts_xmsg(void)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    char dir[] = "/tmp/sxcoreXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    int res = -1;
    CHECK(sx_kernel_call(k, read_xmsg, NULL, &res) == 0 && res == 1);
    CHECK(sx_core_stop(k) == 0);
    CHECK(sx_kernel_call(k, read_xmsg, NULL, &res) == 0 && res == 0);
    sx_kernel_stop(k);
    char cmd[64];
    (void)snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

/* BUGS S31: the root named in SX_FORBIDDEN_ROOT (ctest names the make-run root, build/root) is
 * refused, however it is spelled; another root still starts. The forbidden folder is one this
 * test makes, so nothing outside the test is touched. */
static void test_core_refuses_forbidden_root(void)
{
    char forbidden[] = "/tmp/sxforbidXXXXXX";
    char other[] = "/tmp/sxotherXXXXXX";
    CHECK(mkdtemp(forbidden) != NULL);
    CHECK(mkdtemp(other) != NULL);
    const char *was = getenv("SX_FORBIDDEN_ROOT");
    char saved[512] = "";
    if (was != NULL)
    {
        (void)snprintf(saved, sizeof saved, "%s", was);
    }
    CHECK(setenv("SX_FORBIDDEN_ROOT", forbidden, 1) == 0);
    char spelled[64];
    (void)snprintf(spelled, sizeof spelled, "%s/./", forbidden);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, forbidden) == -1);
    CHECK(sx_core_start(k, spelled) == -1);
    /* The current folder (root NULL) is refused when it is the forbidden one. */
    char cwd[512];
    CHECK(getcwd(cwd, sizeof cwd) != NULL);
    CHECK(chdir(forbidden) == 0);
    CHECK(sx_core_start(k, NULL) == -1);
    CHECK(chdir(cwd) == 0);
    CHECK(sx_core_start(k, other) == 0);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    if (was != NULL)
    {
        CHECK(setenv("SX_FORBIDDEN_ROOT", saved, 1) == 0);
    }
    else
    {
        CHECK(unsetenv("SX_FORBIDDEN_ROOT") == 0);
    }
    char cmd[128];
    (void)snprintf(cmd, sizeof cmd, "rm -rf %s %s", forbidden, other);
    CHECK(system(cmd) == 0);
}

/* Runs on the kernel thread: the XMSG system number ndmonlib holds. */
static int read_xmsg_system(void *arg)
{
    (void)arg;
    return (int)mon_system()->xmsg_system_number;
}

static void write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        CHECK(fputs(text, f) >= 0);
        CHECK(fclose(f) == 0);
    }
}

static int start_and_read_system(const char *dir)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    int res = -1;
    CHECK(sx_kernel_call(k, read_xmsg_system, NULL, &res) == 0);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    return res;
}

/* The XMSG system number is a named setting (owner, 2026-12-05): the record
 * SINTRANX/settings/XMSG.json in the root, with a comment; made with 900 when missing; the core
 * gives it to ndmonlib (mon_xmsg_system_set_number) before XMSG starts. A value that is not a
 * number 1 to 65535 is refused: ndmonlib then has none, and XFP2M stops by name. */
static void test_core_xmsg_system_number(void)
{
    char dir[] = "/tmp/sxcoreXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    CHECK(start_and_read_system(dir) == 900);
    char path[128];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/XMSG.json", dir);
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    char text[1024] = "";
    if (f != NULL)
    {
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = '\0';
        CHECK(fclose(f) == 0);
    }
    CHECK(strstr(text, "\"system_number\"") != NULL && strstr(text, "900") != NULL);
    CHECK(strstr(text, "\"comment\"") != NULL);
    write_text(path, "{ \"system_number\": 102, \"comment\": \"test\" }\n");
    CHECK(start_and_read_system(dir) == 102);
    write_text(path, "{ \"system_number\": \"abc\", \"comment\": \"\" }\n");
    CHECK(start_and_read_system(dir) == 0);
    write_text(path, "{ \"system_number\": 70000 }\n");
    CHECK(start_and_read_system(dir) == 0);
    char cmd[64];
    (void)snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

const TestCase core_tests[] = {
    {"core_xmsg_system_number", test_core_xmsg_system_number},
    {"core_start_stop", test_core_start_stop},
    {"core_starts_xmsg", test_core_starts_xmsg},
    {"core_refuses_forbidden_root", test_core_refuses_forbidden_root},
    {NULL, NULL},
};
