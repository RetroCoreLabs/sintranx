/*
 * core.c - the one SINTRAN core of sintranx (see core.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* realpath */
#include "sx_host.h"
#include "core.h"
#include "sx_discs.h"
#include "nd500_domain.h"

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "mon.h"
#include "mon_config.h"
#include "mon_file_table.h"
#include "mon_host_services.h"
#include "mon_session.h"
#include "mon_xmsg.h"

/* Read and written on the kernel thread only. */
static bool s_started;

/* The XMSG system number setting (owner, 2026-12-05): a named record with a comment, in the host
 * folder SINTRANX/settings beside SINTRANX/services (where the ssh port lives). Made with the
 * default when missing. 900 is the owner's default; lane 2 is system 100. */
#define SX_XMSG_SETTING_DIR    "SINTRANX/settings"
#define SX_XMSG_SETTING_FILE   "SINTRANX/settings/XMSG.json"
#define SX_XMSG_SYSTEM_DEFAULT 900u
#define SX_XMSG_NAME_MAX       15 /* ndmonlib cuts the name at 15 characters (mon_xmsg.h) */
#define SX_XMSG_SETTING_TEXT                                                                  \
    "{\n"                                                                                     \
    "  \"system_number\": 900,\n"                                                             \
    "  \"comment\": \"The XMSG system number of this sintranx: the high word of every magic " \
    "number its ports get, 1 to 65535. Two systems that talk XMSG need different numbers. "   \
    "Read at the start of sintranx.\"\n"                                                      \
    "}\n"

/* The ND-1xx machine setting (owner, 2026-12-18; nd-lang docs/nd1xx-machine-setting-2026-12-18.md): the
 * CPU (100 = ND-100/CX, 110 = ND-110/CX, 120 = ND-120/CX), the floating point (32 or 48 bits) and, since
 * 2026-12-21 (owner), the paging system (mmu: 1 = paging system I, 4 page tables; 2 = paging system II, 16
 * page tables). Made with ND-100/CX, 48 bits and paging system II when missing. sintranx runs programs, not
 * SINTRAN itself; the lane-2 SINTRAN would not start on paging system I (its start-up code writes the paging
 * control register in the 16-table layout), which is why 2 is the default. nd100x takes the value as its
 * [machine] mms key does (machine_setup.c nd100_run_machine_start, Nd100MachineSettings.mms_type). */
#define SX_ND100_SETTING_FILE "SINTRANX/settings/ND100.json"
#define SX_ND100_SETTING_TEXT                                                                      \
    "{\n"                                                                                          \
    "  \"cpu\": 100,\n"                                                                            \
    "  \"fpu\": 48,\n"                                                                             \
    "  \"mmu\": 2,\n"                                                                              \
    "  \"comment\": \"The ND-100 machine programs run on. cpu: 100 (ND-100/CX), 110 (ND-110/CX) "  \
    "or "                                                                                          \
    "120 (ND-120/CX). fpu: the floating point, 48 or 32 bits; a program built for the other size " \
    "runs wrong (SPILL-48 on a 32-bit machine hangs). mmu: the paging system, 2 (paging system "   \
    "II, "                                                                                         \
    "16 page tables) or 1 (paging system I, 4 page tables). MON 262B answers as SINTRAN III does " \
    "on "                                                                                          \
    "that machine. Read at the start of sintranx.\"\n"                                             \
    "}\n"

/* The ND-500 machine setting (nd-lang docs/measurements/xmsg-200b-plan-2026-12-18.md section 16; ndmonlib
 * 23480fc mon_config_set_nd500_machine): the ND-5000 model and the microprogram number, which 60B 23B, 25B and
 * 170B answer from. Made with ND-5800 and 11930 (the lane-2 machine's 170B answer) when missing. ndmonlib says
 * which values it takes. */
#define SX_ND500_SETTING_FILE "SINTRANX/settings/ND500.json"
#define SX_ND500_SETTING_TEXT                                                                           \
    "{\n"                                                                                               \
    "  \"model\": 5800,\n"                                                                              \
    "  \"microprogram\": 11930,\n"                                                                      \
    "  \"comment\": \"The ND-500 machine. model: the ND-5000 model, 5200, 5400, 5500, 5700, 5800, 5830 " \
    "or 5850. microprogram: the microprogram number, 1 to 16383. MON 60B (ND-500 functions 23B, 25B "   \
    "and 170B) answers from them; 5800 and 11930 are the lane-2 machine. Read at the start of "         \
    "sintranx.\"\n"                                                                                     \
    "}\n"

/* The text of a small host file in buf; 0, or -1 when it cannot be read or is too long. */
static int read_small_file(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
    {
        return -1;
    }
    const size_t got = fread(buf, 1, n - 1, f);
    const int bad = ferror(f) || !feof(f);
    (void)fclose(f);
    if (bad)
    {
        return -1;
    }
    buf[got] = '\0';
    return 0;
}

/* The XMSG system number from the setting record in root, made with the default when missing.
 * 0 when the record is refused (the reason goes to stderr): ndmonlib then has no system number
 * and a program that asks for a magic number stops by name. */
static uint16_t xmsg_system_setting(const char *root)
{
    const char *r = (root != NULL) ? root : ".";
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" SX_XMSG_SETTING_FILE, r) >= (int)sizeof path)
    {
        return 0u;
    }
    char text[2048];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        char dir[PATH_MAX];
        (void)snprintf(dir, sizeof dir, "%s/SINTRANX", r);
        (void)sx_mkdir(dir, 0755);
        (void)snprintf(dir, sizeof dir, "%s/" SX_XMSG_SETTING_DIR, r);
        if (sx_mkdir(dir, 0755) != 0 && errno != EEXIST)
        {
            (void)fprintf(stderr, "sintranx: cannot make %s; XMSG has system number %u\n", dir,
                          SX_XMSG_SYSTEM_DEFAULT);
            return (uint16_t)SX_XMSG_SYSTEM_DEFAULT;
        }
        FILE *f = fopen(path, "w");
        if (f != NULL)
        {
            (void)fputs(SX_XMSG_SETTING_TEXT, f);
            (void)fclose(f);
        }
        return (uint16_t)SX_XMSG_SYSTEM_DEFAULT;
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(j, "system_number");
    const double v = cJSON_IsNumber(n) ? n->valuedouble : -1.0;
    cJSON_Delete(j);
    if (v < 1.0 || v > 65535.0 || v != (double)(long)v)
    {
        (void)fprintf(stderr,
                      "sintranx: %s: \"system_number\" is not a whole number 1 to 65535; XMSG "
                      "has no system number, and programs that ask for a magic number stop\n",
                      path);
        return 0u;
    }
    return (uint16_t)v;
}

/* The paging system of the ND-1xx machine setting, read at the core's start (sx_core_nd100_mmu). */
static int s_nd100_mmu;

int sx_core_nd100_mmu(void)
{
    return s_nd100_mmu;
}

/* The ND-100 machine from the setting record in root, made with the default when missing: 0 with
 * *cpu, *fpu and *mmu set, or -1 with the reason on stderr (the file and the value named) when the record
 * is not one of the lists or "cpu" or "fpu" is not there; the core then does not start. No silent default for
 * a bad record. A record with no "mmu" is one written before that key existed and means paging system II. */
static int nd100_machine_setting(const char *root, int *cpu, int *fpu, int *mmu)
{
    const char *r = (root != NULL) ? root : ".";
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" SX_ND100_SETTING_FILE, r) >= (int)sizeof path)
    {
        (void)fprintf(stderr, "sintranx: the path of %s in %s is too long\n", SX_ND100_SETTING_FILE, r);
        return -1;
    }
    char text[2048];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        char dir[PATH_MAX];
        (void)snprintf(dir, sizeof dir, "%s/SINTRANX", r);
        (void)sx_mkdir(dir, 0755);
        (void)snprintf(dir, sizeof dir, "%s/" SX_XMSG_SETTING_DIR, r);
        if (sx_mkdir(dir, 0755) != 0 && errno != EEXIST)
        {
            (void)fprintf(stderr, "sintranx: cannot make %s for %s\n", dir, SX_ND100_SETTING_FILE);
            return -1;
        }
        FILE *f = fopen(path, "w");
        if (f == NULL)
        {
            (void)fprintf(stderr, "sintranx: cannot write %s\n", path);
            return -1;
        }
        (void)fputs(SX_ND100_SETTING_TEXT, f);
        (void)fclose(f);
        *cpu = 100;
        *fpu = 48;
        *mmu = 2;
        return 0;
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "cpu");
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(j, "fpu");
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "mmu");
    const double cv = cJSON_IsNumber(c) ? c->valuedouble : -1.0;
    const double pv = cJSON_IsNumber(p) ? p->valuedouble : -1.0;
    /* No "mmu" key: a record written before 2026-12-21, when the format said "always paging system II" and had
     * no such key; it means 2, as written. A key that is there must be 1 or 2. */
    const double mv = (m == NULL) ? 2.0 : cJSON_IsNumber(m) ? m->valuedouble : -1.0;
    cJSON_Delete(j);
    if (cv != 100.0 && cv != 110.0 && cv != 120.0)
    {
        (void)fprintf(stderr, "sintranx: %s: \"cpu\" is not 100, 110 or 120; sintranx does not start\n", path);
        return -1;
    }
    if (pv != 32.0 && pv != 48.0)
    {
        (void)fprintf(stderr, "sintranx: %s: \"fpu\" is not 32 or 48; sintranx does not start\n", path);
        return -1;
    }
    if (mv != 1.0 && mv != 2.0)
    {
        (void)fprintf(stderr, "sintranx: %s: \"mmu\" is not 1 or 2; sintranx does not start\n",
                      path);
        return -1;
    }
    *cpu = (int)cv;
    *fpu = (int)pv;
    *mmu = (int)mv;
    return 0;
}

/* The ND-500 machine from the setting record in root, made with the default when missing: 0 with *model and
 * *micro set, or -1 with the reason on stderr (the file named) when a key is not there or not a whole number;
 * whether ndmonlib takes the values is checked where it is given them. No silent default for a bad record. */
static int nd500_machine_setting(const char *root, int *model, unsigned *micro)
{
    const char *r = (root != NULL) ? root : ".";
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" SX_ND500_SETTING_FILE, r) >= (int)sizeof path)
    {
        (void)fprintf(stderr, "sintranx: the path of %s in %s is too long\n", SX_ND500_SETTING_FILE, r);
        return -1;
    }
    char text[2048];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        char dir[PATH_MAX];
        (void)snprintf(dir, sizeof dir, "%s/SINTRANX", r);
        (void)sx_mkdir(dir, 0755);
        (void)snprintf(dir, sizeof dir, "%s/" SX_XMSG_SETTING_DIR, r);
        if (sx_mkdir(dir, 0755) != 0 && errno != EEXIST)
        {
            (void)fprintf(stderr, "sintranx: cannot make %s for %s\n", dir, SX_ND500_SETTING_FILE);
            return -1;
        }
        FILE *f = fopen(path, "w");
        if (f == NULL)
        {
            (void)fprintf(stderr, "sintranx: cannot write %s\n", path);
            return -1;
        }
        (void)fputs(SX_ND500_SETTING_TEXT, f);
        (void)fclose(f);
        *model = 5800;
        *micro = 11930u;
        return 0;
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "model");
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(j, "microprogram");
    const double mv = cJSON_IsNumber(m) ? m->valuedouble : -1.0;
    const double pv = cJSON_IsNumber(p) ? p->valuedouble : -1.0;
    cJSON_Delete(j);
    if (mv < 0.0 || mv > 65535.0 || mv != (double)(long)mv)
    {
        (void)fprintf(stderr, "sintranx: %s: \"model\" is not a whole number; sintranx does not start\n", path);
        return -1;
    }
    if (pv < 0.0 || pv > 65535.0 || pv != (double)(long)pv)
    {
        (void)fprintf(stderr, "sintranx: %s: \"microprogram\" is not a whole number; sintranx does not start\n",
                      path);
        return -1;
    }
    *model = (int)mv;
    *micro = (unsigned)pv;
    return 0;
}

/* The main pack (the owner's decision 2026-12-19, ndmonlib BUGS M153): which drive unit and directory name the
 * root folder is. Made with the lane-2 reference pack (DISC-75MB-1 unit 0, PACK-ONE) when missing. The main
 * directory is listed under that name; ENTER-DIRECTORY of that unit answers as SINTRAN does for a unit in use. */
#define SX_PACK_SETTING_FILE "SINTRANX/settings/PACK.json"
#define SX_PACK_SETTING_TEXT                                                                       \
    "{\n"                                                                                          \
    "  \"device\": \"" SX_DISC_MAIN_DEVICE "\",\n"                                                 \
    "  \"unit\": 0,\n"                                                                             \
    "  \"name\": \"" SX_DISC_MAIN_NAME "\",\n"                                                     \
    "  \"size_pages\": 36945,\n"                                                                   \
    "  \"comment\": \"The main pack: the drive unit and directory name this root folder is. "      \
    "device: a "                                                                                   \
    "SINTRAN disc name with a number, unit: 0 to 7, name: the directory name. DISC-75MB-1 unit 0 " \
    "PACK-ONE is the lane-2 reference pack. size_pages: the pack's size in pages, 1 to "           \
    "1073741823, as "                                                                              \
    "DIRECTORY-STATISTICS prints it after OUT OF (lane 2: 36945); without it "                     \
    "DIRECTORY-STATISTICS stops. "                                                                 \
    "Read at the start of sintranx.\"\n"                                                           \
    "}\n"

/* The main pack from the setting record in root, made with the default when missing, given to the disc
 * host: 0, or -1 with the reason on stderr (the file named). No silent default for a bad record. */
static int main_pack_setting(const char *root)
{
    const char *r = (root != NULL) ? root : ".";
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" SX_PACK_SETTING_FILE, r) >= (int)sizeof path)
    {
        (void)fprintf(stderr, "sintranx: the path of %s in %s is too long\n", SX_PACK_SETTING_FILE, r);
        return -1;
    }
    char text[2048];
    char why[200];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        char dir[PATH_MAX];
        (void)snprintf(dir, sizeof dir, "%s/SINTRANX", r);
        (void)sx_mkdir(dir, 0755);
        (void)snprintf(dir, sizeof dir, "%s/" SX_XMSG_SETTING_DIR, r);
        if (sx_mkdir(dir, 0755) != 0 && errno != EEXIST)
        {
            (void)fprintf(stderr, "sintranx: cannot make %s for %s\n", dir, SX_PACK_SETTING_FILE);
            return -1;
        }
        FILE *f = fopen(path, "w");
        if (f == NULL)
        {
            (void)fprintf(stderr, "sintranx: cannot write %s\n", path);
            return -1;
        }
        (void)fputs(SX_PACK_SETTING_TEXT, f);
        (void)fclose(f);
        (void)snprintf(text, sizeof text, "%s", SX_PACK_SETTING_TEXT);
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(j, "device");
    const cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "unit");
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(j, "name");
    /* the pack's size (no key: no size, and DIRECTORY-STATISTICS and 245B stop by name in ndmonlib) */
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(j, "size_pages");
    const double uv = cJSON_IsNumber(u) ? u->valuedouble : -1.0;
    int rc = 0;
    if (!cJSON_IsString(d) || !cJSON_IsString(n) || uv < 0.0 || uv > 7.0 || uv != (double)(int)uv)
    {
        (void)fprintf(stderr, "sintranx: %s: \"device\" and \"name\" must be texts and \"unit\" a whole number 0 to "
                      "7; sintranx does not start\n", path);
        rc = -1;
    }
    else if (sx_discs_set_main_pack(d->valuestring, (int)uv, n->valuestring, why, sizeof why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s: %s; sintranx does not start\n", path, why);
        rc = -1;
    }
    else if (s != NULL && (!cJSON_IsNumber(s) || s->valuedouble < 1.0 ||
                           s->valuedouble > (double)MON_DIRECTORY_MAX_PAGES ||
                           s->valuedouble != (double)(uint32_t)s->valuedouble))
    {
        /* the size the emulated counts allow: 2^30 - 1 (ndmonlib MON_DIRECTORY_MAX_PAGES, read in the L07 carve) */
        (void)fprintf(
            stderr,
            "sintranx: %s: \"size_pages\" is not a whole number 1 to %lu (2^30 - 1); sintranx "
            "does not start\n",
            path, (unsigned long)MON_DIRECTORY_MAX_PAGES);
        rc = -1;
    }
    else if (s != NULL && sx_discs_set_main_size((uint32_t)s->valuedouble, why, sizeof why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s: %s; sintranx does not start\n", path, why);
        rc = -1;
    }
    cJSON_Delete(j);
    return rc;
}

/* The XMSG system name (ndmonlib mon_xmsg_system_set_name; on lane 2 XMSG-COMMAND
 * DEFINE-LOCAL-SYSTEM gives LANE2): the key "system_name" of the same record as the number. Not
 * there, or not a text of 1 to SX_XMSG_NAME_MAX printable characters: no name (""), and a
 * CONNECT-TO that names this system is not routed here. sintranx has no default name. */
static void xmsg_name_setting(const char *root, char *out, size_t n)
{
    out[0] = '\0';
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" SX_XMSG_SETTING_FILE, (root != NULL) ? root : ".") >=
        (int)sizeof path)
    {
        return;
    }
    char text[2048];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        return;
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "system_name");
    const char *s = cJSON_IsString(v) ? v->valuestring : NULL;
    const size_t len = (s != NULL) ? strlen(s) : 0;
    bool ok = len > 0 && len <= SX_XMSG_NAME_MAX && len < n;
    for (size_t i = 0; ok && i < len; i++)
    {
        const unsigned char c = (unsigned char)s[i];
        ok = c > ' ' && c < 0x7Fu; /* printable, no space: which names SINTRAN III takes is not
                                    * checked here */
    }
    if (ok)
    {
        (void)snprintf(out, n, "%s", s);
    }
    else if (s != NULL)
    {
        (void)fprintf(stderr,
                      "sintranx: %s: \"system_name\" is not 1 to %d printable characters without "
                      "a space; XMSG has no system name\n",
                      path, SX_XMSG_NAME_MAX);
    }
    cJSON_Delete(j);
}

/* The folder a root names, made absolute and with "." and ".." and links resolved. A folder that
 * does not exist yet is resolved through its parent, so a root about to be made is still
 * recognised. Returns 0, or -1 when neither resolves. */
static int root_real_path(const char *root, char *out, size_t n)
{
    char buf[PATH_MAX];
    if (sx_realpath((root != NULL) ? root : ".", buf) != NULL)
    {
        return (snprintf(out, n, "%s", buf) < (int)n) ? 0 : -1;
    }
    if (root == NULL)
    {
        return -1;
    }
    char copy[PATH_MAX];
    if (snprintf(copy, sizeof copy, "%s", root) >= (int)sizeof copy)
    {
        return -1;
    }
    size_t len = strlen(copy);
    while (len > 1 && copy[len - 1] == '/')
    {
        copy[--len] = '\0';
    }
    char *slash = strrchr(copy, '/');
    const char *name = (slash != NULL) ? slash + 1 : copy;
    const char *parent = ".";
    if (slash == copy)
    {
        parent = "/";
    }
    else if (slash != NULL)
    {
        *slash = '\0';
        parent = copy;
    }
    if (sx_realpath(parent, buf) == NULL)
    {
        return -1;
    }
    return (snprintf(out, n, "%s/%s", (strcmp(buf, "/") == 0) ? "" : buf, name) < (int)n) ? 0
                                                                                        : -1;
}

int sx_core_root_forbidden(const char *root, char *why, size_t why_size)
{
    const char *forbidden = getenv(SX_FORBIDDEN_ROOT_ENV);
    if (forbidden == NULL || forbidden[0] == '\0')
    {
        return 0;
    }
    char want[PATH_MAX];
    char have[PATH_MAX];
    if (root_real_path(forbidden, want, sizeof want) != 0)
    {
        return 0;
    }
    /* A root that cannot be resolved is compared as given. */
    if (root_real_path(root, have, sizeof have) != 0)
    {
        (void)snprintf(have, sizeof have, "%s", (root != NULL) ? root : ".");
    }
    if (strcmp(want, have) != 0)
    {
        return 0;
    }
    if (why != NULL && why_size > 0)
    {
        (void)snprintf(why, why_size,
                       "refused root %s: it is the make-run root and this is a test run "
                       "(%s, BUGS S31)",
                       have, SX_FORBIDDEN_ROOT_ENV);
    }
    return 1;
}

static int core_start_call(void *arg)
{
    if (s_started)
    {
        return -1;
    }
    /* The ND-100 machine (SINTRANX/settings/ND100.json), read once, before anything starts: a bad record
     * stops the start, named on stderr. */
    /* sintranx and ndmonlib must agree on MonSystem, MonSession and MonProgram: objects built from two
     * versions of mon_session.h read fields at the wrong place with no error (BUGS S108). Stop, named. */
    char layout_why[200];
    if (MON_LAYOUT_CHECK(layout_why, sizeof layout_why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s\n", layout_why);
        return -1;
    }
    int cpu = 0;
    int fpu = 0;
    int mmu = 0;
    if (nd100_machine_setting((const char *)arg, &cpu, &fpu, &mmu) != 0)
    {
        return -1;
    }
    s_nd100_mmu = mmu; /* the nd100 subsystem makes its machine with it (sx_core_nd100_mmu) */
    int nd500_model = 0;
    unsigned nd500_micro = 0;
    if (nd500_machine_setting((const char *)arg, &nd500_model, &nd500_micro) != 0)
    {
        return -1;
    }
    if (main_pack_setting((const char *)arg) != 0)
    {
        return -1;
    }
    mon_config_set_sintran_root((const char *)arg); /* NULL: ndmonlib's default */
    /* The file entry: files in the root's folders through ndmonlib's built-in, files on an entered disc
     * through its image (host/sx_discs.h). Set once, before the first mon_init, so the scratch file
     * mon_init opens is opened through it too. Once only: mon_host_services_set copies the whole table
     * and hands its RT and slicer entries to mon_rt_set_host and mon_slicer_set_host, so a second set
     * after the runner set those (run/run.c install_window_call) would take them away. */
    /* The ND-500 domain host goes in the same one set: 60B places and runs a domain for an ND-100 program
     * through it (subsys/nd500/nd500_domain.h). */
    if (mon_host_services()->directories != sx_discs_host() ||
        mon_host_services()->nd500_domain != sx_nd500_domain_host())
    {
        MonHostServices services = *mon_host_services();
        services.directories = sx_discs_host();
        services.nd500_domain = sx_nd500_domain_host();
        mon_host_services_set(&services);
    }
    mon_init();
    /* SINTRAN III's start: every user's enter count to 0 before anything logs in (lane 2, the silent lane
     * 2026-12-24: the boot loop at 062114B-062116B, level 1; ndmonlib mon_config_users_clear_enter_counts). Once
     * per start. SYSTEM's and RT's own start-up enters that follow it on lane 2 are not built (BUGS S124). */
    (void)mon_config_users_clear_enter_counts();
    /* ndmonlib holds it (262B answers from it); the nd100 subsystem makes its machine from the same values
     * (subsys/nd100/nd100.c nd100_bring_up). */
    char why[160];
    if (mon_config_set_nd100_machine(cpu, fpu, why, sizeof why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s\n", why);
        mon_shutdown();
        return -1;
    }
    /* ndmonlib holds the ND-500 machine (60B 23B, 25B and 170B answer from it) and names a value it does not
     * take. */
    if (mon_config_set_nd500_machine(nd500_model, nd500_micro, why, sizeof why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s (%s)\n", why, SX_ND500_SETTING_FILE);
        mon_shutdown();
        return -1;
    }
    /* The owner's decision (2026-12-09), not SINTRAN III's behaviour: a program name with no type
     * that finds no :PROG also finds a NAME:BPUN, then a NAME:SNX, then a NAME:DOM (same folders,
     * order and shortening as :PROG); the nd100 subsystem runs a :BPUN, the nd500 one a :DOM. On
     * lane 2 a bare name with only a :BPUN or a :DOM gave NO SUCH FILE NAME and a :DOM ran with
     * ND NAME (nd-lang docs/measurements/bare-name-dom-2026-12-09.md; ndmonlib
     * mon_file_set_program_bpun, mon_file_set_program_dom, docs/INTEGRATION.md). */
    mon_file_set_program_bpun(1);
    mon_file_set_program_dom(1);
    /* Nobody sits at ndmonlib's console session: off the list, so terminal 1 (the first of the
     * system's list, BAK01 and SCRATCH01) is free for the first window (mon_session.h,
     * mon_session_remove). */
    mon_session_remove(NULL);
    /* XMSG runs from the start, as on the lane-2 pack, which starts it at boot: XFDUM there gives
     * X 1, one start (ndmonlib mon_xmsg.h, nd-lang probe MONXA). Its system number is the
     * setting SINTRANX/settings/XMSG.json (xmsg_system_setting), given before the start. */
    mon_xmsg_system_set_number(xmsg_system_setting((const char *)arg));
    char name[SX_XMSG_NAME_MAX + 1];
    xmsg_name_setting((const char *)arg, name, sizeof name);
    mon_xmsg_system_set_name(name); /* "" = none */
    mon_xmsg_system_start();
    s_started = true;
    return 0;
}

static int core_stop_call(void *arg)
{
    (void)arg;
    if (!s_started)
    {
        return -1;
    }
    mon_shutdown();
    /* SINTRAN III stopped: its entered directories are gone, and the images are closed. */
    sx_discs_reset();
    s_started = false;
    return 0;
}

int sx_core_start(SxKernel *k, const char *root)
{
    char why[PATH_MAX + 128];
    if (sx_core_root_forbidden(root, why, sizeof why))
    {
        (void)fprintf(stderr, "sintranx: %s\n", why);
        return -1;
    }
    int res = -1;
    if (sx_kernel_call(k, core_start_call, (void *)root, &res) != 0)
    {
        return -1;
    }
    return res;
}

int sx_core_stop(SxKernel *k)
{
    int res = -1;
    if (sx_kernel_call(k, core_stop_call, NULL, &res) != 0)
    {
        return -1;
    }
    return res;
}
