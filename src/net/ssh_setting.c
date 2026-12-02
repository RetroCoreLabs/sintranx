/*
 * ssh_setting.c - the ssh server's setting (see ssh_setting.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "ssh_setting.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "mon_config.h"
#include "mon_file_rights.h"
#include "mon_file_table.h"
#include "mon_path.h"

#define SETTING "(SYSTEM)SSH:SXCF"
#define LINE    128

/* One line "NAME=VALUE" into o. */
static int take_line(const char *line, SxSshOptions *o, char *why, size_t whyn)
{
    if (strcasecmp(line, "ON=YES") == 0 || strcasecmp(line, "ON=NO") == 0)
    {
        o->on = (strcasecmp(line, "ON=YES") == 0);
        return 0;
    }
    if (strncasecmp(line, "PORT=", 5) == 0)
    {
        char *end = NULL;
        const unsigned long v = strtoul(line + 5, &end, 10);
        if (line[5] >= '0' && line[5] <= '9' && *end == '\0' && v >= 1ul && v <= 65535ul)
        {
            o->port = (unsigned)v;
            return 0;
        }
    }
    if (strncasecmp(line, "ADDRESS=", 8) == 0 && line[8] != '\0' &&
        strlen(line + 8) < sizeof o->address)
    {
        (void)snprintf(o->address, sizeof o->address, "%s", line + 8);
        return 0;
    }
    (void)snprintf(why, whyn, "%s: not a line it can have: %s", SETTING, line);
    return -1;
}

int sx_ssh_setting_text(const char *text, size_t n, SxSshOptions *out, char *why, size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0 || n > SX_SSH_SETTING_MAX)
    {
        return -1;
    }
    SxSshOptions o = *out;
    char line[LINE];
    size_t len = 0;
    for (size_t i = 0; i <= n; i++)
    {
        const char c = (i < n) ? (char)((unsigned char)text[i] & 0x7Fu) : '\n';
        if (c != '\r' && c != '\n')
        {
            if (c < ' ' || c > '~' || len + 1 >= sizeof line)
            {
                (void)snprintf(why, whyn, "%s: a line is too long or not text", SETTING);
                return -1;
            }
            line[len++] = c;
            continue;
        }
        line[len] = '\0';
        if (len != 0 && take_line(line, &o, why, whyn) != 0)
        {
            return -1;
        }
        len = 0;
    }
    *out = o;
    return 0;
}

/* May anybody but SYSTEM write the file? -1: yes, or it cannot be told; why says which. */
static int only_system_writes(const char *path, char *why, size_t whyn)
{
    char user[64];
    size_t i = 0;
    for (; mon_config_get_user_at(i, user, sizeof user) == 1; i++)
    {
        unsigned tier = 0;
        char because[256] = "";
        if (strcasecmp(user, "SYSTEM") == 0)
        {
            continue;
        }
        if (mon_rights_for_user(path, user, &tier, because, sizeof because) != 0)
        {
            (void)snprintf(why, whyn, "%s: %s", SETTING, because);
            return -1;
        }
        if ((tier & (MON_RIGHT_W | MON_RIGHT_A | MON_RIGHT_D)) != 0u)
        {
            (void)snprintf(why, whyn, "%s: user %s may change it", SETTING, user);
            return -1;
        }
    }
    if (i == 0)
    {
        (void)snprintf(why, whyn, "%s: there is no user list to look at", SETTING);
        return -1;
    }
    return 0;
}

typedef struct
{
    SxSshOptions *out;
    char *why;
    size_t whyn;
} Job;

static int setting_call(void *arg)
{
    const Job *j = arg;
    char path[1024];
    struct stat st;
    uint8_t *text = NULL;
    size_t n = 0;
    if (mon_translate_path("(SYSTEM)SSH", "SXCF", path, sizeof path) != 0 || stat(path, &st) != 0)
    {
        return 0; /* there is none */
    }
    if (only_system_writes(path, j->why, j->whyn) != 0)
    {
        return -1;
    }
    if (mon_file_host_load(path, SX_SSH_SETTING_MAX, &text, &n) != 0)
    {
        (void)snprintf(j->why, j->whyn, "%s: it cannot be read, or is too long", SETTING);
        return -1;
    }
    const int rc = sx_ssh_setting_text((const char *)text, n, j->out, j->why, j->whyn);
    free(text);
    return rc;
}

int sx_ssh_setting(SxKernel *k, SxSshOptions *out, char *why, size_t whyn)
{
    int rc = -1;
    if (out == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    Job j = {out, why, whyn};
    if (sx_kernel_call(k, setting_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        return -1;
    }
    return rc;
}
