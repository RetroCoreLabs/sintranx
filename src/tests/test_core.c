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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core.h"
#include "mon_config.h"
#include "mon_session.h"
#include "mon_xmsg.h"
#include "sx_files.h"
#include "sx_host.h"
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
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
    CHECK(sx_core_start(k, dir) == 0);
    CHECK(sx_core_start(k, "/other") == -1); /* one core only */
    int res = -1;
    CHECK(sx_kernel_call(k, read_root, NULL, &res) == 0 && res == 0);
    CHECK(strcmp(g_root_seen, dir) == 0);
    CHECK(sx_core_stop(k) == 0);
    CHECK(sx_core_stop(k) == -1);
    sx_kernel_stop(k);
    CHECK(sx_core_start(NULL, NULL) == -1);
    CHECK(sx_tree_remove(dir) == 0);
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
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
    CHECK(sx_core_start(k, dir) == 0);
    int res = -1;
    CHECK(sx_kernel_call(k, read_xmsg, NULL, &res) == 0 && res == 1);
    CHECK(sx_core_stop(k) == 0);
    CHECK(sx_kernel_call(k, read_xmsg, NULL, &res) == 0 && res == 0);
    sx_kernel_stop(k);
    CHECK(sx_tree_remove(dir) == 0);
}

/* BUGS S31: the root named in SX_FORBIDDEN_ROOT (ctest names the make-run root, build/root) is
 * refused, however it is spelled; another root still starts. The forbidden folder is one this
 * test makes, so nothing outside the test is touched. */
static void test_core_refuses_forbidden_root(void)
{
    char forbidden[SX_TEMP_DIR_MAX];
    char other[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(forbidden, sizeof forbidden, "sxforbid") == 0);
    CHECK(sx_temp_dir_make(other, sizeof other, "sxother") == 0);
    const char *was = getenv("SX_FORBIDDEN_ROOT");
    char saved[512] = "";
    if (was != NULL)
    {
        (void)snprintf(saved, sizeof saved, "%s", was);
    }
    CHECK(sx_setenv("SX_FORBIDDEN_ROOT", forbidden) == 0);
    char spelled[SX_TEMP_DIR_MAX + 8];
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
        CHECK(sx_setenv("SX_FORBIDDEN_ROOT", saved) == 0);
    }
    else
    {
        CHECK(sx_unsetenv("SX_FORBIDDEN_ROOT") == 0);
    }
    CHECK(sx_tree_remove(forbidden) == 0);
    CHECK(sx_tree_remove(other) == 0);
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
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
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
    CHECK(sx_tree_remove(dir) == 0);
}

/* SINTRAN III's start sets every user's enter count to 0 (lane 2, the silent lane 2026-12-24, ~/silent-lane/pc6.hits:
 * the boot loop at 062114B-062116B, level 1; ndmonlib mon_config_users_clear_enter_counts). The core's start does
 * it once, before anything logs in: GUEST's 3 in the root's USERS.JSON is 0 after a start, its last-entered time
 * kept. SYSTEM's and RT's own start-up enters (lane 2 ends the start with both at 1) are not built: BUGS S124. */
static void test_core_enter_counts_at_start(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
    char path[SX_TEMP_DIR_MAX + 32];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    write_text(path, "{\"users\":[{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9,"
                     "\"ndfs.enter_count\":3,\"ndfs.last_entered\":12345}]}\n");
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    char text[2048] = "";
    if (f != NULL)
    {
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = '\0';
        CHECK(fclose(f) == 0);
    }
    CHECK(strstr(text, "\"ndfs.enter_count\":\t0") != NULL ||
          strstr(text, "\"ndfs.enter_count\": 0") != NULL ||
          strstr(text, "\"ndfs.enter_count\":0") != NULL);
    CHECK(strstr(text, "12345") != NULL);
    CHECK(sx_tree_remove(dir) == 0);
}

/* Runs on the kernel thread: the ND-100 machine ndmonlib holds and the paging system the core read, as
 * cpu * 10000 + fpu * 10 + mmu. */
static int read_nd100_machine(void *arg)
{
    (void)arg;
    int cpu = 0, fpu = 0;
    mon_config_get_nd100_machine(&cpu, &fpu);
    return cpu * 10000 + fpu * 10 + sx_core_nd100_mmu();
}

/* Start the core on dir and give the machine it read (cpu * 10000 + fpu * 10 + mmu), or -1 when the start was
 * refused. */
static int start_and_read_machine(const char *dir)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    int res = -1;
    if (sx_core_start(k, dir) == 0)
    {
        CHECK(sx_kernel_call(k, read_nd100_machine, NULL, &res) == 0);
        CHECK(sx_core_stop(k) == 0);
    }
    sx_kernel_stop(k);
    return res;
}

/* The ND-1xx machine setting (owner, 2026-12-18; nd-lang docs/nd1xx-machine-setting-2026-12-18.md): the record
 * SINTRANX/settings/ND100.json in the root, {cpu, fpu, mmu}, made with ND-100/CX, 48-bit floating point and
 * paging system II when missing (the defaults, owner 2026-12-21: cpu 100, fpu 48, mmu 2); the core gives it to ndmonlib (mon_config_set_nd100_machine), which 262B answers from, and the nd100
 * subsystem makes its machine from the same values. A value outside the lists, or a key not there, stops the
 * start with the file named: no silent default. */
static void test_core_nd100_machine(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
    CHECK(start_and_read_machine(dir) == 1000482);
    char path[128];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/ND100.json", dir);
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    char text[1024] = "";
    if (f != NULL)
    {
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = '\0';
        CHECK(fclose(f) == 0);
    }
    CHECK(strstr(text, "\"cpu\": 100") != NULL && strstr(text, "\"fpu\": 48") != NULL);
    CHECK(strstr(text, "\"mmu\": 2") != NULL);
    CHECK(strstr(text, "\"comment\"") != NULL);
    write_text(path, "{ \"cpu\": 120, \"fpu\": 32, \"mmu\": 2 }\n");
    CHECK(start_and_read_machine(dir) == 1200322);
    write_text(path, "{ \"cpu\": 110, \"fpu\": 48, \"mmu\": 1 }\n");
    CHECK(start_and_read_machine(dir) == 1100481);
    write_text(path, "{ \"cpu\": 105, \"fpu\": 48, \"mmu\": 2 }\n");
    CHECK(start_and_read_machine(dir) == -1);
    write_text(path, "{ \"cpu\": 100, \"fpu\": 40, \"mmu\": 2 }\n");
    CHECK(start_and_read_machine(dir) == -1);
    write_text(path, "{ \"cpu\": 100, \"mmu\": 2 }\n");
    CHECK(start_and_read_machine(dir) == -1);
    write_text(path, "{ \"cpu\": 100, \"fpu\": 48, \"mmu\": 3 }\n");
    CHECK(start_and_read_machine(dir) == -1);
    write_text(path, "{ \"cpu\": 100, \"fpu\": 48, \"mmu\": 1.5 }\n");
    CHECK(start_and_read_machine(dir) == -1);
    write_text(path, "{ \"cpu\": 100, \"fpu\": 48, \"mmu\": \"2\" }\n");
    CHECK(start_and_read_machine(dir) == -1);
    /* no mmu: a record written before the key existed, when the format said "always paging system II" */
    write_text(path, "{ \"cpu\": 110, \"fpu\": 32 }\n");
    CHECK(start_and_read_machine(dir) == 1100322);
    write_text(path, "not json\n");
    CHECK(start_and_read_machine(dir) == -1);
    CHECK(sx_tree_remove(dir) == 0);
}

static int read_nd500_machine(void *arg)
{
    (void)arg;
    int model = 0;
    unsigned micro = 0;
    mon_config_get_nd500_machine(&model, &micro);
    return model * 100000 + (int)micro;
}

/* Start the core on dir and give the ND-500 machine it read (model * 100000 + microprogram), or -1 when the
 * start was refused. */
static int start_and_read_nd500(const char *dir)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    int res = -1;
    if (sx_core_start(k, dir) == 0)
    {
        CHECK(sx_kernel_call(k, read_nd500_machine, NULL, &res) == 0);
        CHECK(sx_core_stop(k) == 0);
    }
    sx_kernel_stop(k);
    return res;
}

/* The ND-500 machine setting (nd-lang docs/measurements/xmsg-200b-plan-2026-12-18.md section 16; ndmonlib
 * 23480fc): the record SINTRANX/settings/ND500.json in the root, {model, microprogram}, made with ND-5800 and
 * 11930 (the lane-2 machine's 170B answer) when missing; the core gives it to ndmonlib
 * (mon_config_set_nd500_machine), which 60B 23B, 25B and 170B answer from. A value ndmonlib refuses, a key
 * not there, or a record that is not JSON stops the start with the file named: no silent default. */
static void test_core_nd500_machine(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcore") == 0);
    CHECK(start_and_read_nd500(dir) == 580011930);
    char path[128];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/ND500.json", dir);
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    char text[1024] = "";
    if (f != NULL)
    {
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = '\0';
        CHECK(fclose(f) == 0);
    }
    CHECK(strstr(text, "\"model\": 5800") != NULL && strstr(text, "\"microprogram\": 11930") != NULL);
    CHECK(strstr(text, "\"comment\"") != NULL);
    write_text(path, "{ \"model\": 5700, \"microprogram\": 1234 }\n");
    CHECK(start_and_read_nd500(dir) == 570001234);
    write_text(path, "{ \"model\": 5600, \"microprogram\": 1234 }\n");
    CHECK(start_and_read_nd500(dir) == -1);
    write_text(path, "{ \"model\": 5800, \"microprogram\": 0 }\n");
    CHECK(start_and_read_nd500(dir) == -1);
    write_text(path, "{ \"model\": 5800, \"microprogram\": 12.5 }\n");
    CHECK(start_and_read_nd500(dir) == -1);
    write_text(path, "{ \"model\": 5800 }\n");
    CHECK(start_and_read_nd500(dir) == -1);
    write_text(path, "not json\n");
    CHECK(start_and_read_nd500(dir) == -1);
    CHECK(sx_tree_remove(dir) == 0);
}

const TestCase core_tests[] = {
    {"core_nd100_machine", test_core_nd100_machine},
    {"core_enter_counts_at_start", test_core_enter_counts_at_start},
    {"core_nd500_machine", test_core_nd500_machine},
    {"core_xmsg_system_number", test_core_xmsg_system_number},
    {"core_start_stop", test_core_start_stop},
    {"core_starts_xmsg", test_core_starts_xmsg},
    {"core_refuses_forbidden_root", test_core_refuses_forbidden_root},
    {NULL, NULL},
};
