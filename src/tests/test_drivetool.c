/*
 * test_drivetool.c - unit tests for the Disc drives tool (apps/drives_tool.h): its rows, and a floppy put
 * in and taken out through sx_drives_call, the function the MCP tools disc_* call too.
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

#include "core.h"
#include "drives_tool.h"
#include "kernel.h"
#include "ndfs/filesystem.h"
#include "ndfs/image_creator.h"
#include "run.h"
#include "sx_discs.h"
#include "sx_files.h"
#include "sx_host.h"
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
    CHECK(sx_temp_dir_make(w->dir, sizeof w->dir, "sxdrv") == 0);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n", f);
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

/* An empty floppy image with the directory name, written to path. 0 made. */
static int make_floppy(const char *path, const char *name)
{
    ndfs_filesystem_t *fs = NULL;
    ndfs_image_options_t opts;
    ndfs_image_options_init(&opts);
    opts.template_type = NDFS_TMPL_FLOPPY_12MB;
    (void)snprintf(opts.directory_name, sizeof opts.directory_name, "%s", name);
    if (ndfs_create_image(&fs, &opts) != NDFS_OK)
    {
        return -1;
    }
    FILE *f = fopen(path, "wb");
    int rc = f != NULL ? 0 : -1;
    uint8_t page[NDFS_PAGE_SIZE];
    const uint32_t pages = ndfs_get_total_pages(fs);
    for (uint32_t p = 0; p < pages && rc == 0; p++)
    {
        rc = (ndfs_read_disk_page(fs, p, page) == NDFS_OK && fwrite(page, 1, sizeof page, f) == sizeof page) ? 0 : -1;
    }
    if (f != NULL && fclose(f) != 0)
    {
        rc = -1;
    }
    ndfs_close(fs);
    return rc;
}

static void test_rows_and_change(void)
{
    World w;
    world_up(&w);
    static char rows[8][SX_DRIVES_ROW_MAX];
    char img[SX_TEMP_DIR_MAX + 32];
    char out[700];
    char device[32];
    int unit = -1;
    (void)snprintf(img, sizeof img, "%s/FLOPPY-A.IMG", w.dir);
    CHECK(make_floppy(img, "DRIVEFLOP") == 0);

    /* Both floppy units shown, empty. */
    CHECK(sx_drives_rows(w.r, rows, 8) == 2u);
    CHECK(strcmp(rows[0], "FLOPPY-DISC-1 UNIT 0 : empty") == 0);
    CHECK(strcmp(rows[1], "FLOPPY-DISC-1 UNIT 1 : empty") == 0);
    CHECK(sx_drives_row_unit(rows[1], device, sizeof device, &unit) == 0 && strcmp(device, "FLOPPY-DISC-1") == 0 &&
          unit == 1);

    /* Put in unit 1: the row shows the image and its directory. */
    CHECK(sx_drives_call(w.r, "mount", "FLOPPY-DISC-1", 1, img, out, sizeof out) == 0);
    CHECK(sx_drives_rows(w.r, rows, 8) == 2u);
    CHECK(strcmp(rows[0], "FLOPPY-DISC-1 UNIT 0 : empty") == 0);
    CHECK(strncmp(rows[1], "FLOPPY-DISC-1 UNIT 1 : ", 23) == 0 && strstr(rows[1], img) != NULL &&
          strstr(rows[1], "DRIVEFLOP") != NULL);

    /* Refusals come back as text. */
    CHECK(sx_drives_call(w.r, "mount", "FLOPPY-DISC-1", 1, img, out, sizeof out) == -1 && out[0] != '\0');
    CHECK(sx_drives_call(w.r, "mount", "FLOPPY-DISC-1", 0, NULL, out, sizeof out) == -1 && out[0] != '\0');
    CHECK(sx_drives_call(w.r, "eject", "FLOPPY-DISC-1", 1, NULL, out, sizeof out) == -1 &&
          strcmp(out, "no disc action eject") == 0);

    /* Taken out: empty again. */
    CHECK(sx_drives_call(w.r, "unmount", "FLOPPY-DISC-1", 1, NULL, out, sizeof out) == 0);
    CHECK(sx_drives_rows(w.r, rows, 8) == 2u && strcmp(rows[1], "FLOPPY-DISC-1 UNIT 1 : empty") == 0);
    CHECK(sx_drives_row_unit("no unit here", device, sizeof device, &unit) == -1);

    const SxNativeProgram *p = sx_drives_tool_program();
    CHECK(p != NULL && strcmp(p->name, "Disc drives") == 0);
    world_down(&w);
}

const TestCase drivetool_tests[] = {
    {"drivetool_rows_and_change", test_rows_and_change},
    {NULL, NULL},
};
