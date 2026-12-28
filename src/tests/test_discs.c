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

#include <stdbool.h>
#include <stdint.h>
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

/* A floppy image with the directory `name`, the user SYSTEM and SYSTEM's file HELLO:DATA holding the
 * `len` bytes at `data`, written to path. 0 made. */
static int make_floppy_bytes(const char *path, const char *name, const uint8_t *data, size_t len)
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
    int rc = ndfs_write_file(fs, "SYSTEM/HELLO:DATA", data, len) == NDFS_OK ? 0 : -1;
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

/* make_floppy_bytes with HELLO:DATA holding the text. */
static int make_floppy(const char *path, const char *name, const char *text)
{
    return make_floppy_bytes(path, name, (const uint8_t *)text, strlen(text));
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
    /* The lane-2 pack's initial command, the main pack's own unit (the root folder, by default DISC-75MB-1
     * unit 0, PACK-ONE): the first time nothing printed, as at lane 2's boot; then UNIT OCCUPIED
     * (enter-main-pack-lane2-2026-12-19.md). */
    CHECK(type("ENTER-DIRECTORY PACK-ONE,DISC-75MB-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY PACK-ONE,DISC-75MB-1,0") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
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

/* The DIR INDEX (BUGS S110), as lane 2 gave it with two floppy units and two SCSI IDs (ND-500 lane,
 * 2026-12-24, ~/n500-lane/dirix2/transcript.txt): floppies count from 40, other discs from 1 (0 is the main
 * pack); a device and unit gets its number at its first ENTER-DIRECTORY even when that ENTER fails, keeps it
 * after, and RELEASE-DIRECTORY does not give it back. */
static void test_dir_index(void)
{
    char a[SX_TEMP_DIR_MAX + 32];
    char b[SX_TEMP_DIR_MAX + 32];
    char c[SX_TEMP_DIR_MAX + 32];
    char why[200];
    MonDirectoryInfo d;
    CHECK(start() == 0);
    (void)snprintf(a, sizeof a, "%s/FLOPPY-A.IMG", s_dir);
    (void)snprintf(b, sizeof b, "%s/FLOPPY-B.IMG", s_dir);
    (void)snprintf(c, sizeof c, "%s/SCSI-C.IMG", s_dir);
    CHECK(make_floppy(a, "FLOPPYA", "a") == 0 && make_floppy(b, "FLOPPYB", "b") == 0 &&
          make_floppy(c, "SCSIPACK", "c") == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, a, why, sizeof why) == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 1, b, why, sizeof why) == 0);
    CHECK(sx_disc_mount("DISC-SCSI-1", 0, c, why, sizeof why) == 0);

    /* Lane 2 step 1: unit 1 first gets 40, unit 0 after it 41. */
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,1") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("FLOPPYB", &d) == 0 && d.index == 40);
    CHECK(mon_directory_find("FLOPPYA", &d) == 0 && d.index == 41);
    /* The name index (243B's A): one per device name, from 1 in the order first used; both floppy units
     * share it; the main pack's device 0 (lane 2, MONFK and MONFK2). */
    CHECK(mon_directory_find("FLOPPYB", &d) == 0 && d.has_name_index && d.name_index == 1);
    CHECK(mon_directory_find("FLOPPYA", &d) == 0 && d.has_name_index && d.name_index == 1);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.has_name_index && d.name_index == 0);

    /* Step 2: SCSI unit 1 (no pack; lane 2 TRANSFER ERROR, which sintranx stops by name) takes 1, so
     * unit 0 gets 2. */
    CHECK(type("ENTER-DIRECTORY ,DISC-SCSI-1,1") == MON_COMMAND_NOT_SUPPORTED);
    CHECK(type("ENTER-DIRECTORY ,DISC-SCSI-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("SCSIPACK", &d) == 0 && d.index == 2);
    CHECK(mon_directory_find("SCSIPACK", &d) == 0 && d.has_name_index && d.name_index == 2);

    /* Step 3: both released, SCSI 0 entered first and floppy 0 after: again 2 and 41. */
    CHECK(type("RELEASE-DIRECTORY SCSIPACK") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("RELEASE-DIRECTORY FLOPPYA") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY ,DISC-SCSI-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("SCSIPACK", &d) == 0 && d.index == 2);
    CHECK(mon_directory_find("FLOPPYA", &d) == 0 && d.index == 41);
    CHECK(mon_directory_find("FLOPPYB", &d) == 0 && d.index == 40);
    stop();

    /* A new start counts again from 40 and 1 (lane 2: a fresh boot gave the first floppy 40; a restart
     * inside one run is not measured, BUGS S110). */
    CHECK(start() == 0);
    (void)snprintf(a, sizeof a, "%s/FLOPPY-A.IMG", s_dir);
    CHECK(make_floppy(a, "FLOPPYA", "a") == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, a, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("FLOPPYA", &d) == 0 && d.index == 40);
    stop();

    /* Lane 2 run r1: a refused ENTER of a new device name takes its name number too; run rb: a new start
     * counts again. Here DISC-SCSI-1 unit 1 (no pack, refused) comes first, so the floppy is name 2. */
    CHECK(start() == 0);
    (void)snprintf(a, sizeof a, "%s/FLOPPY-A.IMG", s_dir);
    CHECK(make_floppy(a, "FLOPPYA", "a") == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, a, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,DISC-SCSI-1,1") == MON_COMMAND_NOT_SUPPORTED);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("FLOPPYA", &d) == 0 && d.index == 40 && d.has_name_index &&
          d.name_index == 2);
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

    /* Host times at whole seconds, and their SINTRAN dates by ndmonlib's one date rule (mon_clock.h). */
    struct tm h1 = {.tm_year = 126, .tm_mon = 2, .tm_mday = 10, .tm_hour = 8, .tm_min = 30, .tm_sec = 15, .tm_isdst = -1};
    struct tm h3 = {.tm_year = 126, .tm_mon = 3, .tm_mday = 2, .tm_hour = 17, .tm_min = 45, .tm_sec = 50, .tm_isdst = -1};
    struct tm h4 = {.tm_year = 126, .tm_mon = 4, .tm_mday = 20, .tm_hour = 6, .tm_min = 5, .tm_sec = 4, .tm_isdst = -1};
    const time_t t1 = mktime(&h1);
    const time_t t3 = mktime(&h3);
    const time_t t4 = mktime(&h4);

    /* The object entry of HELLO:DATA given known words. */
    ndfs_filesystem_t *fs = NULL;
    ndfs_object_update_t u;
    memset(&u, 0, sizeof u);
    u.fields = NDFS_OBJ_ALL_FIELDS;
    u.access_bits = 0x04FFu;
    u.file_type_flags = 0u;
    u.total_open_count = 4u;
    u.date_created = mon_nd_date_of(t1);
    u.last_read_date = 0x22222222u;
    u.last_write_date = mon_nd_date_of(t3);
    CHECK(ndfs_open_file(img, false, &fs) == NDFS_OK);
    CHECK(ndfs_update_object(fs, "SYSTEM/HELLO:DATA", &u) == NDFS_OK);
    /* The entry as norskdata-ndfs reads it: the words served read only below come from here. */
    ndfs_object_entry_t oe;
    memset(&oe, 0, sizeof oe);
    CHECK(ndfs_get_object_entry(fs, "HELLO:DATA", "SYSTEM", &oe) == NDFS_OK);
    ndfs_close(fs);

    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)HELLO", "DATA", host, sizeof host) == 0);
    CHECK(mon_xat_path(host, xat, sizeof xat) == 0);
    CHECK(mon_hf_stat(xat, &st) == 0 && st.exists && st.is_plain && st.size > 0u);

    /* Read: the words of the entry. */
    CHECK(mon_xat_get_u32(host, MON_XAT_DATE_CREATED_KEY, &v, why, sizeof why) == 1 && v == mon_nd_date_of(t1));
    CHECK(mon_xat_get_u32(host, MON_XAT_LAST_READ_KEY, &v, why, sizeof why) == 1 && v == 0x22222222u);
    CHECK(mon_xat_get_u32(host, MON_XAT_LAST_WRITE_KEY, &v, why, sizeof why) == 1 && v == mon_nd_date_of(t3));
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 4u);
    CHECK(mon_xat_get_number(host, MON_XAT_RIGHTS_KEY, &n, why, sizeof why) == 1 && n == 0x04FF);
    CHECK(mon_xat_get_number(host, MON_XAT_FILE_TYPE_FLAGS_KEY, &n, why, sizeof why) == 1 && n == 0);
    /* A disc keeps no host times: they are the entry's SINTRAN dates turned back by the same rule (the owner's
     * decision 2026-12-19, BUGS S111), and the file's own host time is its last-write date the same way. */
    CHECK(mon_xat_get_time(host, MON_XAT_HOST_CREATED_KEY, &t, why, sizeof why) == 1 && t == (int64_t)t1);
    CHECK(mon_xat_get_time(host, MON_XAT_HOST_WRITTEN_KEY, &t, why, sizeof why) == 1 && t == (int64_t)t3);
    CHECK(mon_hf_stat(host, &st) == 0 && st.exists && st.mtime == (int64_t)t3);
    CHECK(mon_xat_get_bool(host, MON_XAT_PARITY_KEY, why, sizeof why) == 0);
    CHECK(mon_xat_get_number(host, MON_XAT_PAGES_IN_FILE_KEY, &n, why, sizeof why) == 0);
    /* Read only, for ndmonlib's FILE-STATISTICS (agreed with the second MON lane, 2026-12-21): the FILE number,
     * the pages the file holds on the disc, the two version links and the entry's own slot, in the units the
     * links use. ndfs.pages_in_file stays out: ndmonlib gives those pages back to a USERS.JSON quota on a delete
     * (mon_file_table.c mon_file_release_pages). */
    CHECK(mon_xat_get_number(host, "ndfs.file_number", &n, why, sizeof why) == 1 &&
          n == (long)oe.file_number);
    CHECK(mon_xat_get_number(host, "ndfs.disc_pages_in_file", &n, why, sizeof why) == 1 &&
          n == (long)oe.pages_in_file && n > 0);
    CHECK(mon_xat_get_number(host, "ndfs.next_version", &n, why, sizeof why) == 1 &&
          n == (long)oe.next_version);
    CHECK(mon_xat_get_number(host, "ndfs.prev_version", &n, why, sizeof why) == 1 &&
          n == (long)oe.prev_version);
    CHECK(mon_xat_get_number(host, "ndfs.object_slot", &n, why, sizeof why) == 1 &&
          n == (long)oe.object_index);
    /* Written back unchanged: taken. Changed: refused by name, the entry left as it was. */
    CHECK(mon_xat_set_number(host, "ndfs.file_number", (long)oe.file_number, why, sizeof why) == 0);
    CHECK(mon_xat_set_number(host, "ndfs.file_number", (long)oe.file_number + 1, why, sizeof why) ==
          -1);
    CHECK(mon_xat_set_number(host, "ndfs.disc_pages_in_file", (long)oe.pages_in_file + 1, why,
                             sizeof why) == -1);
    CHECK(mon_xat_set_number(host, "ndfs.next_version", (long)oe.next_version + 1, why,
                             sizeof why) == -1);
    CHECK(mon_xat_set_number(host, "ndfs.prev_version", (long)oe.prev_version + 1, why,
                             sizeof why) == -1);
    CHECK(mon_xat_set_number(host, "ndfs.object_slot", (long)oe.object_index + 1, why,
                             sizeof why) == -1);
    CHECK(mon_xat_get_number(host, "ndfs.file_number", &n, why, sizeof why) == 1 &&
          n == (long)oe.file_number);

    /* Write: the words the entry has. */
    CHECK(mon_xat_set_u32(host, MON_XAT_OPEN_COUNT_KEY, 5u, why, sizeof why) == 0);
    CHECK(mon_xat_set_u32(host, MON_XAT_LAST_READ_KEY, 0x44444444u, why, sizeof why) == 0);
    CHECK(mon_xat_set_number(host, MON_XAT_RIGHTS_KEY, 0x0421, why, sizeof why) == 0);
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 5u);
    /* The same value again writes nothing; a value the same as the entry's is no change. */
    CHECK(mon_xat_set_time(host, MON_XAT_HOST_WRITTEN_KEY, (int64_t)t3, why, sizeof why) == 0);
    CHECK(mon_xat_set_bool(host, MON_XAT_PARITY_KEY, 0, why, sizeof why) == 0);

    /* A host time written: the entry's date by the rule. */
    CHECK(mon_xat_set_time(host, MON_XAT_HOST_WRITTEN_KEY, (int64_t)t4, why, sizeof why) == 0);
    CHECK(mon_xat_get_u32(host, MON_XAT_LAST_WRITE_KEY, &v, why, sizeof why) == 1 && v == mon_nd_date_of(t4));

    /* A new file made on the disc through ndmonlib's create path (it writes ndfs.host_created). */
    char made[512];
    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)MADE", "DATA", made, sizeof made) == 0);
    mon_config_set_current_user("SYSTEM"); /* the creator: ndmonlib keeps it as rights.owner */
    CHECK(mon_file_create_empty(made, false, why, sizeof why) == 0);
    CHECK(mon_xat_get_u32(made, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 0u);
    CHECK(mon_xat_get_u32(made, MON_XAT_DATE_CREATED_KEY, &v, why, sizeof why) == 1 && v != 0u);
    /* The disc's own page count is served for a file just made too: ndmonlib takes the pages from it (second MON
     * lane, ndmonlib 3166562: then it keeps no "no page yet" mark for a disc file). A new empty file holds none. */
    CHECK(mon_xat_get_number(made, "ndfs.disc_pages_in_file", &n, why, sizeof why) == 1 && n == 0);

    /* Another user makes a file in SYSTEM's area. Lane 2 (nd-lang docs/measurements/
     * file-in-another-users-area-lane2-2026-12-19.md): user A, a friend of B with directory access, made
     * (B)AFILE:DATA; its object entry is in B's object block, filed under B, and holds nothing of A. So the
     * creator ndmonlib writes (rights.owner) is taken and kept nowhere, and the disc gives no creator. */
    char made2[512];
    char owner[64];
    CHECK(mon_translate_path("(TESTFLOPPY:SYSTEM)MADE2", "DATA", made2, sizeof made2) == 0);
    mon_config_set_current_user("OTHER");
    CHECK(mon_file_create_empty(made2, false, why, sizeof why) == 0);
    mon_config_set_current_user("SYSTEM");
    CHECK(mon_xat_get_u32(made2, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 0u);
    CHECK(mon_xat_get_string(made2, "rights.owner", owner, sizeof owner, why, sizeof why) == 0);

    /* Refused: keys the entry has no place for. */
    CHECK(mon_xat_set_bool(host, MON_XAT_PARITY_KEY, 1, why, sizeof why) == -1);
    CHECK(mon_xat_set_number(host, MON_XAT_PAGES_IN_FILE_KEY, 10, why, sizeof why) == -1);
    /* The creator: taken, kept nowhere (no place in the entry, and SINTRAN keeps none: lane 2 above) */
    CHECK(mon_xat_set_string(host, "rights.owner", "OTHER", why, sizeof why) == 0);
    CHECK(mon_xat_get_string(host, "rights.owner", owner, sizeof owner, why, sizeof why) == 0);
    CHECK(mon_xat_set_number(host, "no.such.key", 1, why, sizeof why) == -1);
    CHECK(mon_xat_get_u32(host, MON_XAT_OPEN_COUNT_KEY, &v, why, sizeof why) == 1 && v == 5u);

    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);

    /* The image itself holds the written words. */
    ndfs_object_entry_t e;
    CHECK(ndfs_open_file(img, true, &fs) == NDFS_OK);
    CHECK(ndfs_get_object_entry(fs, "HELLO:DATA", "SYSTEM", &e) == NDFS_OK);
    CHECK(e.total_open_count == 5u && e.last_read_date == 0x44444444u && e.access_bits == 0x0421u);
    CHECK(e.date_created == mon_nd_date_of(t1) && e.last_write_date == mon_nd_date_of(t4));
    ndfs_close(fs);
    stop();
}

/* The main pack (the root folder) is the drive unit and name the root's setting says (ndmonlib BUGS M153,
 * the owner's decision 2026-12-19); the default is the lane-2 reference pack. ENTER-DIRECTORY of its unit
 * answers as lane 2 did (nd-lang docs/measurements/initial-command-fails-lane2-2026-12-10.md and
 * enter-main-pack-lane2-2026-12-19.md). */
static void test_main_pack(void)
{
    char why[200];
    MonDirectoryInfo d;
    CHECK(start() == 0);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.is_main && strcmp(d.device, "DISC-75MB-1") == 0 && d.unit == 0);
    /* Before the main pack's first ENTER-DIRECTORY (as at boot): another name is not measured. */
    CHECK(type("ENTER-DIRECTORY NOPACK DISC-75MB-1 0") == MON_COMMAND_NOT_SUPPORTED && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.is_main); /* still the one main directory */
    CHECK(type("ENTER-DIRECTORY NOPACK DISC-75MB-1 0") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
    CHECK(type("ENTER-DIRECTORY PACK-ONE,DISC-75MB-1,0") == MON_COMMAND_DONE && strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
    /* Another SINTRAN disc sintranx has no drive for: still stopped by name. */
    CHECK(type("ENTER-DIRECTORY ,DISC-75MB-1,0") == MON_COMMAND_DONE && strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
    CHECK(type("ENTER-DIRECTORY PACK,DISC-75MB-1,0") == MON_COMMAND_DONE && strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
    /* Another unit of that drive, and a SINTRAN disc sintranx has no drive for: still stopped by name. */
    CHECK(type("ENTER-DIRECTORY PACK-ONE,DISC-75MB-1,1") == MON_COMMAND_NOT_SUPPORTED && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY X,DISC-75MB-2,0") == MON_COMMAND_NOT_SUPPORTED && s_n == 0u);
    stop();

    /* Another setting: the main pack is called what it says. */
    CHECK(sx_discs_set_main_pack("DISC-FLOPPY-1", 0, "X", why, sizeof why) == -1);
    CHECK(sx_discs_set_main_pack("DISC-75MB-1", 8, "X", why, sizeof why) == -1);
    CHECK(sx_discs_set_main_pack("DISC-75MB-1", 0, "bad name", why, sizeof why) == -1);
    CHECK(sx_discs_set_main_pack("DISC-75MB-2", 1, "MYPACK", why, sizeof why) == 0);
    CHECK(start() == 0);
    CHECK(mon_directory_find("MYPACK", &d) == 0 && d.is_main && strcmp(d.device, "DISC-75MB-2") == 0 && d.unit == 1);
    CHECK(type("ENTER-DIRECTORY MYPACK,DISC-75MB-2,1") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(type("ENTER-DIRECTORY OTHER,DISC-75MB-2,1") == MON_COMMAND_DONE &&
          strcmp(s_out, "\r\nUNIT OCCUPIED\r\n") == 0);
    stop(); /* sx_discs_reset: the default again */
    CHECK(start() == 0);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.is_main);
    stop();
}

/* The main pack's size in pages (ndmonlib MonDirectoryInfo.size_pages, BUGS M174; the owner's decision 2026-12-21:
 * set per root in SINTRANX/settings/PACK.json). 36945 is what DIRECTORY-STATISTICS printed after OUT OF for PACK-ONE
 * on lane 2. At most 2^30 - 1 (MON_DIRECTORY_MAX_PAGES, read in the L07 DIRST carve); no size given: 0. */
static void test_main_size(void)
{
    char why[200];
    MonDirectoryInfo d;
    CHECK(start() == 0);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.is_main && d.size_pages == 0u);
    stop();
    CHECK(sx_discs_set_main_size(MON_DIRECTORY_MAX_PAGES + 1u, why, sizeof why) == -1 &&
          strstr(why, "size") != NULL);
    CHECK(sx_discs_set_main_size(0u, why, sizeof why) == -1);
    CHECK(sx_discs_set_main_size(MON_DIRECTORY_MAX_PAGES, why, sizeof why) == 0);
    CHECK(sx_discs_set_main_size(36945u, why, sizeof why) == 0);
    CHECK(start() == 0);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.is_main && d.size_pages == 36945u);
    CHECK(type("ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0") == MON_COMMAND_DONE && s_n == 0u);
    CHECK(mon_directory_find("PACK-ONE", &d) == 0 && d.size_pages == 36945u);
    stop(); /* sx_discs_reset: no size again */
}

/* DIRECTORY-STATISTICS's four numbers of a directory on a disc image come from the image (sx_discs.c
 * fill_info): its size, the unreserved pages it keeps, the free pages of its bit file and their longest
 * run. A fresh 1.2 MB floppy of the test: 616 pages, as lane 2 printed for floppy 210691D04-XX-01D
 * (boot 129). That image's other three numbers (1 unreserved, 304 unused, largest area 200) are not
 * checked here: the image is not in this repository (it is in the ND software archive, md5
 * 73abcb7e552e5690afdfc0771a2b8fd0). Here: the counts are the image's own, unused never above the size
 * and the largest area never above unused, and a file of 20 pages in place of one of 1 page takes 19 or more from unused. */
static void test_disc_counts(void)
{
    char img[SX_TEMP_DIR_MAX + 32];
    char why[200];
    CHECK(start() == 0);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-A.IMG", s_dir);
    CHECK(make_floppy(img, "TESTFLOPPY", "hello") == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    MonDirectoryInfo d;
    CHECK(mon_directory_find("TESTF", &d) == 0);
    CHECK(d.has_disc_counts);
    CHECK(d.size_pages == 616u);
    CHECK(d.pages_unused > 0u && d.pages_unused <= d.size_pages);
    CHECK(d.largest_free_area > 0u && d.largest_free_area <= d.pages_unused);
    CHECK(d.pages_unreserved <= d.size_pages);
    const uint32_t unused_before = d.pages_unused;
    /* And DIRECTORY-STATISTICS prints them (the lines lane 2 printed, boot 129). */
    char want[160];
    (void)snprintf(want, sizeof want, "%u PAGES UNRESERVED AND %u PAGES UNUSED OUT OF 616 PAGES",
                   (unsigned)d.pages_unreserved, (unsigned)d.pages_unused);
    CHECK(type("DIRECTORY-STATISTICS TESTFLOPPY,TERMINAL") == MON_COMMAND_DONE &&
          strstr(s_out, want) != NULL);
    (void)snprintf(want, sizeof want, "MAXIMUM UNUSED CONTIGUOUS AREA ON DIRECTORY %u PAGES",
                   (unsigned)d.largest_free_area);
    CHECK(strstr(s_out, want) != NULL);

    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);

    /* The same floppy with a file of 20 pages in place of the 1-page HELLO: unused is 19 or more lower
     * (measured here: 608, then 589), so the counts are read from the image, not fixed. */
    static uint8_t big[20u * NDFS_PAGE_SIZE];
    memset(big, 0x41, sizeof big);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-B.IMG", s_dir);
    CHECK(make_floppy_bytes(img, "TESTFLOPPY", big, sizeof big) == 0);
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    MonDirectoryInfo after;
    CHECK(mon_directory_find("TESTF", &after) == 0);
    CHECK(after.has_disc_counts && after.size_pages == 616u);
    CHECK(after.pages_unused + 19u <= unused_before);
    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);
    stop();
}

/* 244B GetDirEntry's words 5 to 20 for an entered floppy are its directory record: bytes 2016 to 2047 of the
 * floppy's first page, high byte first (ndmonlib MonDirectoryInfo.dir_record; lane 2, APPGB boots 4, 308 and
 * 584, byte-equal to the floppy images; Question 67). The words expected are read here from the image file
 * itself, so the test does not lean on the code it checks. */
static void test_dir_record(void)
{
    char img[SX_TEMP_DIR_MAX + 32];
    char why[200];
    CHECK(start() == 0);
    (void)snprintf(img, sizeof img, "%s/FLOPPY-R.IMG", s_dir);
    CHECK(make_floppy(img, "TESTFLOPPY", "hello") == 0);
    uint8_t raw[32] = {0};
    FILE *f = fopen(img, "rb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        CHECK(fseek(f, 2016L, SEEK_SET) == 0 && fread(raw, 1, sizeof raw, f) == sizeof raw);
        (void)fclose(f);
    }
    bool any = false;
    for (size_t i = 0; i < sizeof raw; i++)
    {
        any = any || raw[i] != 0u;
    }
    CHECK(any); /* the record holds the directory name, so a page of zeros would prove nothing */
    CHECK(sx_disc_mount("FLOPPY-DISC-1", 0, img, why, sizeof why) == 0);
    CHECK(type("ENTER-DIRECTORY ,FLOPPY-DISC-1,0") == MON_COMMAND_DONE && s_n == 0u);
    MonDirectoryInfo d;
    CHECK(mon_directory_find("TESTF", &d) == 0);
    CHECK(d.has_dir_record);
    for (int k = 0; k < 16; k++)
    {
        CHECK(d.dir_record[k] == (uint16_t)((raw[2 * k] << 8) | raw[2 * k + 1]));
    }
    CHECK(type("RELEASE-DIRECTORY TESTFLOPPY") == MON_COMMAND_DONE);
    CHECK(sx_disc_unmount("FLOPPY-DISC-1", 0, why, sizeof why) == 0);
    stop();
}

const TestCase discs_tests[] = {
    {"discs_dir_record", test_dir_record},
    {"discs_counts", test_disc_counts},
    {"discs_main_pack", test_main_pack},
    {"discs_main_size", test_main_size},
    {"discs_enter_release", test_enter_release},
    {"discs_files_on_floppy", test_files_on_floppy},
    {"discs_side_files", test_side_files},
    {"discs_dir_index", test_dir_index},
    {NULL, NULL},
};
