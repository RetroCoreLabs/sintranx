/*
 * admin.c - the group ADMIN (see admin.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "admin.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_config.h"
#include "system_file.h"

#define GROUPS_NAME "(SYSTEM)GROUPS"
#define GROUPS_TYPE "SXGR"
#define GROUPS      GROUPS_NAME ":" GROUPS_TYPE
#define KEY         "ADMIN="
#define LINE        512

typedef struct
{
    const char *user;
    bool in; /* the file names the user */
    char why[320];
} Job;

/* Is the name in the user list? */
static bool is_user(const char *name)
{
    char user[64];
    for (size_t i = 0; mon_config_get_user_at(i, user, sizeof user) == 1; i++)
    {
        if (strcasecmp(user, name) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The line "ADMIN=NAME,NAME". */
static int take_line(Job *j, char *line)
{
    if (strncasecmp(line, KEY, sizeof KEY - 1) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, GROUPS ": not a line it can have: %.80s", line);
        return -1;
    }
    char *name = line + sizeof KEY - 1;
    while (name != NULL)
    {
        char *comma = strchr(name, ',');
        if (comma != NULL)
        {
            *comma = '\0';
        }
        if (!is_user(name))
        {
            (void)snprintf(j->why, sizeof j->why, GROUPS ": there is no user '%.64s'", name);
            return -1;
        }
        j->in = j->in || strcasecmp(name, j->user) == 0;
        name = (comma != NULL) ? comma + 1 : NULL;
    }
    return 0;
}

/* The text, bit 7 (SINTRAN's parity) left out; empty lines are passed over. */
static int take_text(Job *j, const uint8_t *text, size_t n)
{
    char line[LINE];
    size_t len = 0;
    bool had = false;
    for (size_t i = 0; i <= n; i++)
    {
        const char c = (i < n) ? (char)(text[i] & 0x7Fu) : '\n';
        if (c != '\r' && c != '\n')
        {
            if (c < ' ' || c > '~' || len + 1 >= sizeof line)
            {
                (void)snprintf(j->why, sizeof j->why, GROUPS ": a line is too long or not text");
                return -1;
            }
            line[len++] = c;
            continue;
        }
        line[len] = '\0';
        if (len != 0 && had)
        {
            (void)snprintf(j->why, sizeof j->why, GROUPS ": more than one line");
            return -1;
        }
        if (len != 0 && take_line(j, line) != 0)
        {
            return -1;
        }
        had = had || len != 0;
        len = 0;
    }
    return 0;
}

static int admin_call(void *arg)
{
    Job *j = arg;
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_system_file_load(GROUPS_NAME, GROUPS_TYPE, SX_ADMIN_FILE_MAX, &text, &n,
                                        j->why, sizeof j->why);
    if (got <= 0)
    {
        return got;
    }
    const int rc = take_text(j, text, n);
    free(text);
    return rc;
}

bool sx_admin(SxRunner *r, const char *user)
{
    if (r == NULL || user == NULL || user[0] == '\0')
    {
        return false;
    }
    Job j = {.user = user};
    int rc = -1;
    if (sx_kernel_call(sx_runner_kernel(r), admin_call, &j, &rc) != 0)
    {
        return false; /* the kernel thread is stopping */
    }
    if (rc != 0)
    {
        SDL_Log("the group ADMIN is SYSTEM alone: %s", j.why);
    }
    return strcasecmp(user, "SYSTEM") == 0 || (rc == 0 && j.in);
}
