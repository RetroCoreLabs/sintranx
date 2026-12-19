/*
 * test_discs.c - disc images in drive units and the file entry through them (host/sx_discs.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The tests make a SINTRAN root and floppy images of their own in the temporary folder (images made
 * with norskdata-ndfs, never a real disc), set the entry before mon_init as sintranx does, and type the
 * commands at ndmonlib's @ prompt. The answers expected are lane 2's (nd-lang
 * docs/measurements/core-round29-2026-12-14.md section 4, command files FLE1 and FLE2).
 */
#define _XOPEN_SOURCE 700

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mon.h"
#include "mon_command_line.h"
#include "mon_config.h"
#include "mon_file_table.h"
#include "mon_host_files.h"
#include "mon_host_services.h"
#include "mon_path.h"
#include "mon_file_rights.h"
#include "mon_xat.h"
#include "ndfs/filesystem.h"
#include "ndfs/image_creator.h"
#include "sx_discs.h"
#include "sx_files.h"
#include "sx_host.h"
#include "test.h"

static char s_out[2048];
static size_t s_n;

static void put(void *context, int ch)
{
    (void)context;
    if (s_n + 1u < sizeof s_out)
    {
        s_out[s_n++] = (char)ch;
        s_out[s_n] = '\0';
    }
}
static ConsoleIO s_io = {.write_char = put};

static int type(const char *line)
{
    MonCommandStep step;
    s_n = 0;
    s_out[0] = '\0';
    return mon_command_begin(line, NULL, 0, &step);
}

/* A floppy image with the directory `name`, the user SYSTEM and SYSTEM's file HELLO:DATA holding
 * `text`, written to path. 0 made. */
static int make_floppy(const char *path, const char *name, const char *text)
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
    (void)ndfs_add_user(fs, "SYSTEM", 200u); /* NDFS_ERR_EXISTS when the template has it: fine */
    int rc = ndfs_write_file(fs, "SYSTEM/HELLO:DATA", (const uint8_t *)text, strlen(text)) == NDFS_OK ? 0 : -1;
    FILE *f = (rc == 0) ? fopen(path, "wb") : NULL;
    if (f == NULL)
    {
        ndfs_close(fs);
        return -1;
    }
    uint8_t page[NDFS_PAGE_SIZE];
    const uint32_t pages = ndfs_get_total_pages(fs);
    for (uint32_t p = 0; p < pages && rc == 0; p++)
    {
        rc = (ndfs_read_disk_page(fs, p, page) == NDFS_OK && fwrite(page, 1, sizeof page, f) == sizeof page) ? 0 : -1;
    }
    if (fclose(f) != 0)
    {
        rc = -1;
    }
    ndfs_close(fs);
    return rc;
}

static char s_dir[SX_TEMP_DIR_MAX];

/* The root (USERS.JSON with SYSTEM, its folder), the entry set, ndmonlib started on it. */
static int start(void)
{
    char p[SX_TEMP_DIR_MAX + 32];
    if (sx_temp_dir_make(s_dir, sizeof s_dir, "sxdsc") != 0)
    {
        return -1;
    }
    (void)snprintf(p, sizeof p, "%s/USERS.JSON", s_dir);
    FILE *f = fopen(p, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}", f);
    (void)fclose(f);
    (void)snprintf(p, sizeof p, "%s/SYSTEM", s_dir);
    if (sx_mkdir(p, 0700u) != 0)
    {
        return -1;
    }
    MonHostServices h = {0};
    h.directories = sx_discs_host();
    mon_host_services_set(&h);
    mon_config_set_sintran_root(s_dir);
    mon_init();
    mon_file_table_set_console(&s_io);
    return 0;
}

static void stop(void)
{
    mon_shutdown();
    mon_host_services_set(NULL);
    sx_discs_reset();
    (void)sx_tree_remove(s_dir);
}

static void test_enter_release(void)
{
    char img[SX_TEMP_DIR_MAX + 32];
    char why[200];
    CHECK(start() == 0);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-A.IMG", s_dir);
    CHECK(make_floppy(img, "TESTFLOPPY", "hello") == 0);

    /* No image in the unit: not measured, ndmonlib stops by name and prints nothing. */
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_NOT_SUPPORTED && s_n == 0u);

    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == -1); /* the unit holds one */
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 2, img, why, sizeof why) == -1); /* units 0 and 1 */

    CHECK(type("ENTER-DIRECTORY OTHER,FLOPPY-DISC-1,0") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nDIRECTORY NOT ON SPECIFIED UNIT\r\n") == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,7") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nNO SUCH LOGICAL UNIT\r\n") == 0);
    CHECK(type("ENTER-DIRECTORY ,NO-SUCH-DEVICE,0") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nNO SUCH DEVICE NAME\r\n") == 0);
    /* The lane-2 pack's initial command: a SINTRAN disc sintranx has no drive for, which may be the main
     * directory's (ndmonlib BUGS M153): stopped by name, nothing printed. */
    CHECK(type("ENTER-DIRECTORY PACK-ONE,DISC-75MB-1,0") == MON_COMMAND_NOT_SUPPORTED && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);

    MonDirectoryInfo d;
    CHECK(mon_directory_find("TESTF", &d) == 0 && strcmp(d.device, "FLOPPY-DISC-1") == 0 && d.unit == 0);

    /* Entered: not taken out until released. */
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == -1);
    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("TESTF", &d) == 026);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);
    stop();
}

/* A file on the entered floppy read through the entry; a new file written and read back from the
 * image itself; a floppy changed for another while sintranx runs. */
static void test_files_on_floppy(void)
{
    char img[SX_TEMP_DIR_MAX + 32];
    char img2[SX_TEMP_DIR_MAX + 32];
    char why[200];
    char host[512];
    char buf[64];
    MonHostFile *f = NULL;
    CHECK(start() == 0);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-A.IMG", s_dir);
    (void)snprintf(img2, sizeof img2, "%s/FLOPPY-B.IMG", s_dir);
    CHECK(make_floppy(img, "TESTFLOPPY", "hello") == 0);
    CHECK(make_floppy(img2, "SECONDFLOP", "second") == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);

    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)HELLO", "DATA", host, sizeof host) == 0);
    CHECK(mon_hf_exists(host));
    CHECK(mon_hf_open(host, "rb", &f) == 0);
    memset(buf, 0, sizeof buf);
    CHECK(mon_hf_pread(f, 0, buf, sizeof buf) == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK(mon_hf_close(f) == 0);

    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)NEW", "DATA", host, sizeof host) == 0);
    CHECK(!mon_hf_exists(host));
    CHECK(mon_hf_open(host, "wb", &f) == 0);
    CHECK(mon_hf_pwrite(f, 0, "written", 7) == 7);
    CHECK(mon_hf_close(f) == 0);

    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);

    /* The image itself holds the new file. */
    ndfs_filesystem_t *fs = NULL;
    uint8_t *data = NULL;
    size_t n = 0;
    CHECK(ndfs_open_file(img, true, &fs) == NDFS_OK);
    CHECK(ndfs_read_file(fs, "SYSTEM/NEW:DATA", &data, &n) == NDFS_OK && n == 7u && memcmp(data, "written", 7) == 0);
    ndfs_free_data(data);
    ndfs_close(fs);

    /* The floppy changed: the other one entered in the same unit. */
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img2, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_translate_path("(SECONDFLOP:SYSTEM)HELLO", "DATA", host, sizeof host) == 0);
    CHECK(mon_hf_open(host, "rb", &f) == 0);
    memset(buf, 0, sizeof buf);
    CHECK(mon_hf_pread(f, 0, buf, sizeof buf) == 6 && memcmp(buf, "second", 6) == 0);
    CHECK(mon_hf_close(f) == 0);
    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)HELLO", "DATA", host, sizeof host) == -1); /* 026B */
    stop();
}

/* The side file of a file on a disc: its keys read from the file's object entry, and written into it for
 * the words the entry has; a key the entry has no place for refused (sintranx BUGS.md S109 settled). */
static void test_side_files(void)
{
    char img[SX_TEMP_DIR_MAX + 32];
    char why[300];
    char host[512];
    char xat[540];
    uint32_t v = 0;
    long n = 0;
    int64_t t = -1;
    MonHostStat st;
    CHECK(start() == 0);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-A.IMG", s_dir);
    CHECK(make_floppy(img, "TESTFLOPPY", "hello") == 0);

    /* The object entry of HELLO:DATA given known words. */
    ndfs_filesystem_t *fs = NULL;
    ndfs_object_update_t u;
    memset(&u, 0, sizeof u);
    u.fields = NDFS_OBJ_ALL_FIELDS;
    u.access_bits = 0x04FFu;
    u.file_type_flags = 0u;
    u.total_open_count = 4u;
    u.date_created = 0x11111111u;
    u.last_read_date = 0x22222222u;
    u.last_write_date = 0x33333333u;
    CHECK(ndfs_open_file(img, false, &fs) == NDFS_OK);
    CHECK(ndfs_update_object(fs, "SYSTEM/HELLO:DATA", &u) == NDFS_OK);
    ndfs_close(fs);

    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)HELLO", "DATA", host, sizeof host) == 0);
    CHECK(mon_xat_path(host, xat, sizeof xat) == 0);
    CHECK(mon_hf_stat(xat, &st) == 0 && st.exists && st.is_plain && st.size > 0u);

    /* Read: the words of the entry. */
    CHECK(mon_xat_get_u32(host, MON_XAT_DATE_CREATED_KEY, &v, why, sizeof why) == 1 && v == 0x11111111u);
    CHECK(mon_xat_get_u32(host, MON_XAT_LAST_READ_KEY, &v, why, sizeof why) == 1 && v == 0x22222222u);
    CHECK(mon_xat_get_u32(host, MON_XAT_LAST_WRITE_KEY, &v, why, sizeof why) == 1 && v == 0x33333333u);
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 4u);
    CHECK(mon_xat_get_number(host, MON_XAT_RIGHTS_KEY, &n, why, sizeof why) == 1 && n == 0x04FF);
    CHECK(mon_xat_get_number(host, MON_XAT_FILE_TYPE_FLAGS_KEY, &n, why, sizeof why) == 1 && n == 0);
    /* A disc has no host times: 0, the same as the file's own host time, so nothing counts as a host edit. */
    CHECK(mon_xat_get_time(host, MON_XAT_HOST_WRITTEN_KEY, &t, why, sizeof why) == 1 && t == 0);
    CHECK(mon_hf_stat(host, &st) == 0 && st.exists && st.mtime == 0);
    CHECK(mon_xat_get_bool(host, MON_XAT_PARITY_KEY, why, sizeof why) == 0);
    CHECK(mon_xat_get_number(host, MON_XAT_PAGES_IN_FILE_KEY, &n, why, sizeof why) == 0);

    /* Write: the words the entry has. */
    CHECK(mon_xat_set_u32(host, MON_XAT_OPEN_COUNT_KEY, 5u, why, sizeof why) == 0);
    CHECK(mon_xat_set_u32(host, MON_XAT_LAST_READ_KEY, 0x44444444u, why, sizeof why) == 0);
    CHECK(mon_xat_set_number(host, MON_XAT_RIGHTS_KEY, 0x0421, why, sizeof why) == 0);
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 5u);
    /* The same value again writes nothing; a value the same as the entry's is no change. */
    CHECK(mon_xat_set_time(host, MON_XAT_HOST_WRITTEN_KEY, 0, why, sizeof why) == 0);
    CHECK(mon_xat_set_bool(host, MON_XAT_PARITY_KEY, 0, why, sizeof why) == 0);

    /* Refused: keys the entry has no place for. */
    CHECK(mon_xat_set_time(host, MON_XAT_HOST_WRITTEN_KEY, 12345, why, sizeof why) == -1);
    CHECK(mon_xat_set_bool(host, MON_XAT_PARITY_KEY, 1, why, sizeof why) == -1);
    CHECK(mon_xat_set_number(host, MON_XAT_PAGES_IN_FILE_KEY, 10, why, sizeof why) == -1);
    CHECK(mon_xat_set_string(host, "rights.owner", "SYSTEM", why, sizeof why) == -1);
    CHECK(mon_xat_set_number(host, "no.such.key", 1, why, sizeof why) == -1);
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 5u);

    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);

    /* The image itself holds the written words. */
    ndfs_object_entry_t e;
    CHECK(ndfs_open_file(img, true, &fs) == NDFS_OK);
    CHECK(ndfs_get_object_entry(fs, "HELLO:DATA", "SYSTEM", &e) == NDFS_OK);
    CHECK(e.total_open_count == 5u && e.last_read_date == 0x44444444u && e.access_bits == 0x0421u);
    CHECK(e.date_created == 0x11111111u && e.last_write_date == 0x33333333u);
    ndfs_close(fs);
    stop();
}

const TestCase discs_tests[] = {
    {"discs_enter_release", test_enter_release},
    {"discs_files_on_floppy", test_files_on_floppy},
    {"discs_side_files", test_side_files},
    {NULL, NULL},
};
