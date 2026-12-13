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
    mon_config_set_sintran_root((const char *)arg); /* NULL: ndmonlib's default */
    mon_init();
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
