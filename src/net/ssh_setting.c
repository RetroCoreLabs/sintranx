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

#include "system_file.h"

#define SETTING_NAME "(SYSTEM)SSH"
#define SETTING_TYPE "SXCF"
#define SETTING      SETTING_NAME ":" SETTING_TYPE
#define LINE         128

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

typedef struct
{
    SxSshOptions *out;
    char *why;
    size_t whyn;
} Job;

static int setting_call(void *arg)
{
    const Job *j = arg;
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_system_file_load(SETTING_NAME, SETTING_TYPE, SX_SSH_SETTING_MAX, &text, &n,
                                        j->why, j->whyn);
    if (got <= 0)
    {
        return got;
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
