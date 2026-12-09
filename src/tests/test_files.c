/*
 * test_files.c - the screen elements' layout (ui/ui.h) and the file browser (apps/files.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The browser tests make a SINTRAN root of their own in /tmp (users SYSTEM and GUEST), click
 * where a person would, and read what the browser shows. No window is opened.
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
#include "files.h"
#include "kernel.h"
#include "run.h"
#include "test.h"
#include "ui.h"

/* ---- list layout ---- */

static void test_list_hit(void)
{
    const SxTheme *t = sx_ui_default_theme();
    const int rh = sx_ui_row_h(t);
    const SxRect area = {100, 50, 200, rh * 5}; /* title row + 4 rows */
    CHECK(sx_ui_list_visible(t, area) == 4);
    CHECK(sx_ui_list_hit(t, area, 0, 10, 110, 50 + 1) == -1);              /* the title row */
    CHECK(sx_ui_list_hit(t, area, 0, 10, 110, 50 + rh + 1) == 0);          /* first row */
    CHECK(sx_ui_list_hit(t, area, 0, 10, 110, 50 + (3 * rh) + 1) == 2);
    CHECK(sx_ui_list_hit(t, area, 3, 10, 110, 50 + rh + 1) == 3);          /* scrolled */
    CHECK(sx_ui_list_hit(t, area, 0, 2, 110, 50 + (3 * rh) + 1) == -1);    /* below the last */
    CHECK(sx_ui_list_hit(t, area, 0, 10, 99, 50 + rh + 1) == -1);          /* left of it */
    CHECK(sx_ui_list_follow(t, area, 0, 6) == 3);  /* row 6 brought into view at the bottom */
    CHECK(sx_ui_list_follow(t, area, 5, 2) == 2);  /* row 2 above the view */
    CHECK(sx_ui_list_follow(t, area, 1, 3) == 1);  /* already in view */
}

/* ---- the browser ---- */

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

/* The middle of row `row` of a list area. */
static void row_point(SxRect area, int row, int *x, int *y)
{
    const int rh = sx_ui_row_h(sx_ui_default_theme());
    *x = area.x + 10;
    *y = area.y + rh + (row * rh) + (rh / 2);
}

static bool has_line(const char *const *lines, size_t n, const char *text)
{
    for (size_t i = 0; i < n; i++)
    {
        if (strstr(lines[i], text) != NULL)
        {
            return true;
        }
    }
    return false;
}

/* As GUEST: the users of the root; a click on GUEST lists GUEST's files; a click on a file
 * shows its owner and rights; a double click on a :BPUN asks for it to be started, on a :DATA
 * it does not. */
static void test_browser(void)
{
    char dir[] = "/tmp/sxfilXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    /* Two files of GUEST's, made through ndmonlib as a terminal would. */
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(sx_session_command(r, s, "CREATE-FILE", "SXDOC:DATA,0", why, sizeof why) == 0);
    CHECK(sx_session_command(r, s, "CREATE-FILE", "SXPRG:BPUN,0", why, sizeof why) == 0);
    CHECK(sx_session_command(r, s, "CREATE-FILE", "SXTXT:SYMB,0", why, sizeof why) == 0);

    SxFiles *f = sx_files_create(r, "GUEST", 0);
    CHECK(f != NULL);
    CHECK(strcmp(sx_files_user(f), "GUEST") == 0);
    size_t n = 0;
    const char *const *users = sx_files_user_rows(f, &n);
    CHECK(n == 2 && strcmp(users[1], "GUEST") == 0);
    /* It opens on the user's own folder: GUEST's files are listed before any click. */
    (void)sx_files_file_rows(f, &n);
    CHECK(n == 3);

    const SxRect content = {0, 0, 960, 480};
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    int x = 0;
    int y = 0;
    SxFilesAction act;
    row_point(ur, 1, &x, &y);
    sx_files_click(f, content, x, y, 1, &act);
    CHECK(act.kind == SX_FILES_NOTHING);
    const char *const *files = sx_files_file_rows(f, &n);
    int doc = -1;
    int prg = -1;
    int txt = -1;
    for (size_t i = 0; i < n; i++)
    {
        doc = (strcmp(files[i], "SXDOC:DATA") == 0) ? (int)i : doc;
        prg = (strcmp(files[i], "SXPRG:BPUN") == 0) ? (int)i : prg;
        txt = (strcmp(files[i], "SXTXT:SYMB") == 0) ? (int)i : txt;
    }
    CHECK(doc >= 0 && prg >= 0 && txt >= 0);

    row_point(fr, doc, &x, &y);
    sx_files_click(f, content, x, y, 2, &act);
    CHECK(act.kind == SX_FILES_NOTHING); /* a :DATA file is not started */
    const char *const *info = sx_files_info(f, &n);
    CHECK(has_line(info, n, "(GUEST)SXDOC:DATA"));
    CHECK(has_line(info, n, "Owner: GUEST"));
    CHECK(has_line(info, n, "You (GUEST): RWACD")); /* the own tier of a new file */
    /* FILE-STATISTICS facts of a file ndmonlib just made: 0 bytes, a creation date. */
    CHECK(has_line(info, n, "Bytes: 0"));
    CHECK(has_line(info, n, "Created: "));
    if (!has_line(info, n, "Bytes: 0"))
    {
        for (size_t i = 0; i < n; i++)
        {
            printf("info: %s\n", info[i]);
        }
    }

    row_point(fr, prg, &x, &y);
    sx_files_click(f, content, x, y, 2, &act);
    CHECK(act.kind == SX_FILES_START_PROGRAM);
    CHECK(strcmp(act.program, "(GUEST)SXPRG:BPUN") == 0);
    row_point(fr, txt, &x, &y);
    sx_files_click(f, content, x, y, 2, &act);
    CHECK(act.kind == SX_FILES_EDIT && strcmp(act.program, "(GUEST)SXTXT:SYMB") == 0);
    sx_files_click(f, content, x, y, 1, &act);
    CHECK(act.kind == SX_FILES_NOTHING);

    sx_files_destroy(r, f);
    sx_console_close(c);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)nftw(dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* The mouse wheel scrolls the list it is over: with more files than rows, the files below the
 * last shown row can be reached and clicked (before this, nothing scrolled the browser and only
 * the first rows could ever be chosen). */
static void test_wheel(void)
{
    char dir[] = "/tmp/sxfilXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    for (int i = 0; i < 30; i++)
    {
        char spec[32];
        (void)snprintf(spec, sizeof spec, "SXF%02d:DATA,0", i);
        CHECK(sx_session_command(r, s, "CREATE-FILE", spec, why, sizeof why) == 0);
    }
    SxFiles *f = sx_files_create(r, "GUEST", 0);
    CHECK(f != NULL);
    size_t n = 0;
    const char *const *files = sx_files_file_rows(f, &n);
    CHECK(n == 30);
    const SxRect content = {0, 0, 960, 240};
    SxRect ur;
    SxRect fr;
    SxRect ir;
    sx_files_layout(content, &ur, &fr, &ir);
    const int visible = sx_ui_list_visible(sx_ui_default_theme(), fr);
    CHECK(visible > 0 && visible < 30);
    int x = 0;
    int y = 0;
    row_point(fr, 0, &x, &y);
    sx_files_wheel(f, content, x, y, -100); /* far down: stops at the last row */
    row_point(fr, visible - 1, &x, &y);
    SxFilesAction act;
    sx_files_click(f, content, x, y, 1, &act);
    size_t lines = 0;
    const char *const *info = sx_files_info(f, &lines);
    CHECK(has_line(info, lines, "(GUEST)SXF29:DATA"));
    row_point(fr, 0, &x, &y);
    sx_files_wheel(f, content, x, y, 100); /* back to the top */
    sx_files_click(f, content, x, y, 1, &act);
    info = sx_files_info(f, &lines);
    CHECK(has_line(info, lines, "(GUEST)SXF00:DATA"));
    (void)files;

    sx_files_destroy(r, f);
    sx_console_close(c);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)nftw(dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

const TestCase files_tests[] = {
    {"ui_list_hit", test_list_hit},
    {"files_browser", test_browser},
    {"files_wheel", test_wheel},
    {NULL, NULL},
};
