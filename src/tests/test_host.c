/*
 * test_host.c - the host layer's folders (host/sx_files.h): a new temporary folder, a tree
 * taken away.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "sx_files.h"
#include "sx_host.h"
#include "test.h"

/* Write a short file: 0, or -1. */
static int put_file(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    const int ok = (fputs("x\n", f) >= 0);
    return (fclose(f) == 0 && ok) ? 0 : -1;
}

/* Two new folders: both made, both empty, not the same; their names start with the prefix. */
static void test_temp_dir(void)
{
    char a[SX_TEMP_DIR_MAX];
    char b[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(a, sizeof a, "sxhost") == 0);
    CHECK(sx_temp_dir_make(b, sizeof b, "sxhost") == 0);
    CHECK(strcmp(a, b) != 0);
    CHECK(strstr(a, "/sxhost") != NULL);
    CHECK(strchr(a, '\\') == NULL);
    struct stat st;
    CHECK(stat(a, &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(sx_tree_remove(a) == 0);
    CHECK(sx_tree_remove(b) == 0);
    CHECK(stat(a, &st) != 0);
    /* Too small a buffer and missing arguments are refused. */
    char tiny[4];
    CHECK(sx_temp_dir_make(tiny, sizeof tiny, "sxhost") == -1);
    CHECK(sx_temp_dir_make(NULL, 10, "sxhost") == -1 && errno == EINVAL);
}

/* A tree two levels deep with files at each level goes; a path that is not there is 0. */
static void test_tree_remove(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtree") == 0);
    char p[SX_TEMP_DIR_MAX + 32];
    (void)snprintf(p, sizeof p, "%s/one", dir);
    CHECK(sx_mkdir(p, 0700u) == 0);
    (void)snprintf(p, sizeof p, "%s/one/two", dir);
    CHECK(sx_mkdir(p, 0700u) == 0);
    (void)snprintf(p, sizeof p, "%s/top.txt", dir);
    CHECK(put_file(p) == 0);
    (void)snprintf(p, sizeof p, "%s/one/two/deep.txt", dir);
    CHECK(put_file(p) == 0);
    CHECK(sx_tree_remove(dir) == 0);
    struct stat st;
    CHECK(stat(dir, &st) != 0 && errno == ENOENT);
    CHECK(sx_tree_remove(dir) == 0);
    CHECK(sx_tree_remove(NULL) == -1);
}

const TestCase host_tests[] = {
    {"host_temp_dir", test_temp_dir},
    {"host_tree_remove", test_tree_remove},
    {NULL, NULL},
};
