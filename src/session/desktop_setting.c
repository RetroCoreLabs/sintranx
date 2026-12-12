/*
 * desktop_setting.c - a user's desktop colours (see desktop_setting.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "desktop_setting.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "mon_file_table.h"
#include "mon_path.h"
#include "system_file.h"

#define SETTING_NAME "DESKTOP"
#define SETTING_TYPE "SXCF"
#define LINE         128

/* Take the blanks off both ends of a piece of a line, in place. */
static char *trimmed(char *p)
{
    while (*p == ' ')
    {
        p++;
    }
    size_t len = strlen(p);
    while (len > 0 && p[len - 1] == ' ')
    {
        p[--len] = '\0';
    }
    return p;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f')
    {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F')
    {
        return c - 'A' + 10;
    }
    return -1;
}

void sx_desktop_user_defaults(SxDesktopUser *u)
{
    if (u == NULL)
    {
        return;
    }
    u->backdrop = SX_DESKTOP_BACKDROP;
    u->has_backdrop = false;
    u->taskbar = SX_DESKTOP_TASKBAR;
    u->has_taskbar = false;
    u->keys = SX_DESKTOP_KEYS_SYSTEM;
}

int sx_desktop_colour_take(const char *text, uint32_t *out)
{
    if (text == NULL || out == NULL)
    {
        return -1;
    }
    char copy[LINE];
    if (strlen(text) >= sizeof copy)
    {
        return -1;
    }
    (void)snprintf(copy, sizeof copy, "%s", text);
    const char *p = trimmed(copy);
    if (p[0] != '#' || strlen(p) != 7u)
    {
        return -1;
    }
    uint32_t v = 0;
    for (int i = 1; i < 7; i++)
    {
        const int d = hex_digit(p[i]);
        if (d < 0)
        {
            return -1;
        }
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return 0;
}

/* One line: "backdrop = #RRGGBB" or "taskbar = #RRGGBB". */
static int take_line(const char *spec, const char *line, SxDesktopUser *u, char *why, size_t whyn)
{
    char copy[LINE];
    (void)snprintf(copy, sizeof copy, "%s", line);
    char *eq = strchr(copy, '=');
    if (eq != NULL)
    {
        *eq = '\0';
        const char *name = trimmed(copy);
        if (strcasecmp(name, "keys") == 0)
        {
            const char *word = trimmed(eq + 1);
            if (strcasecmp(word, "sintran") == 0)
            {
                u->keys = SX_DESKTOP_KEYS_SINTRAN;
                return 0;
            }
            if (strcasecmp(word, "pc") == 0)
            {
                u->keys = SX_DESKTOP_KEYS_PC;
                return 0;
            }
        }
        uint32_t colour = 0;
        if (sx_desktop_colour_take(eq + 1, &colour) == 0)
        {
            if (strcasecmp(name, "backdrop") == 0)
            {
                u->backdrop = colour;
                u->has_backdrop = true;
                return 0;
            }
            if (strcasecmp(name, "taskbar") == 0)
            {
                u->taskbar = colour;
                u->has_taskbar = true;
                return 0;
            }
        }
    }
    (void)snprintf(why, whyn, "%s: not a line it can have: %s", spec, line);
    return -1;
}

/* The lines of a file into out, all or nothing. */
static int take_text(const char *spec, const char *text, size_t n, SxDesktopUser *out, char *why,
                     size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0 || n > SX_DESKTOP_SETTING_MAX)
    {
        return -1;
    }
    SxDesktopUser u = *out;
    char line[LINE];
    size_t len = 0;
    for (size_t i = 0; i <= n; i++)
    {
        const char c = (i < n) ? (char)((unsigned char)text[i] & 0x7Fu) : '\n';
        if (c != '\r' && c != '\n')
        {
            if (c < ' ' || c > '~' || len + 1 >= sizeof line)
            {
                (void)snprintf(why, whyn, "%s: a line is too long or not text", spec);
                return -1;
            }
            line[len++] = c;
            continue;
        }
        line[len] = '\0';
        if (len != 0 && take_line(spec, line, &u, why, whyn) != 0)
        {
            return -1;
        }
        len = 0;
    }
    *out = u;
    return 0;
}

int sx_desktop_user_text(const char *text, size_t n, SxDesktopUser *out, char *why, size_t whyn)
{
    return take_text(SETTING_NAME ":" SETTING_TYPE, text, n, out, why, whyn);
}

int sx_desktop_user_format(const SxDesktopUser *u, char *out, size_t cap)
{
    if (u == NULL || out == NULL || cap == 0)
    {
        return -1;
    }
    out[0] = '\0';
    size_t used = 0;
    const struct
    {
        bool set;
        const char *name;
        uint32_t colour;
    } lines[2] = {{u->has_backdrop, "backdrop", u->backdrop}, {u->has_taskbar, "taskbar", u->taskbar}};
    for (int i = 0; i < 2; i++)
    {
        if (!lines[i].set)
        {
            continue;
        }
        const int w = snprintf(out + used, cap - used, "%s = #%06X\r\n", lines[i].name,
                               (unsigned)(lines[i].colour & 0xFFFFFFu));
        if (w < 0 || (size_t)w >= cap - used)
        {
            out[0] = '\0';
            return -1;
        }
        used += (size_t)w;
    }
    if (u->keys != SX_DESKTOP_KEYS_SYSTEM)
    {
        const int w = snprintf(out + used, cap - used, "keys = %s\r\n",
                               (u->keys == SX_DESKTOP_KEYS_PC) ? "pc" : "sintran");
        if (w < 0 || (size_t)w >= cap - used)
        {
            out[0] = '\0';
            return -1;
        }
        used += (size_t)w;
    }
    return (int)used;
}

typedef struct
{
    const char *user;
    SxDesktopUser *out;
    const SxDesktopUser *in;
    char *why;
    size_t whyn;
} UserJob;

/* On the kernel thread: (USER)DESKTOP:SXCF read, if it is there and counts. */
static int user_load_call(void *arg)
{
    const UserJob *j = arg;
    char name[64];
    char spec[80];
    (void)snprintf(name, sizeof name, "(%s)" SETTING_NAME, j->user);
    (void)snprintf(spec, sizeof spec, "%s:%s", name, SETTING_TYPE);
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_user_file_load(j->user, name, SETTING_TYPE, SX_DESKTOP_SETTING_MAX, &text,
                                      &n, j->why, j->whyn);
    if (got <= 0)
    {
        return got;
    }
    const int rc = take_text(spec, (const char *)text, n, j->out, j->why, j->whyn);
    free(text);
    return rc;
}

int sx_desktop_user_load(SxKernel *k, const char *user, SxDesktopUser *out, char *why, size_t whyn)
{
    int rc = -1;
    if (user == NULL || user[0] == '\0' || strlen(user) > 16 || out == NULL || why == NULL ||
        whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    UserJob j = {user, out, NULL, why, whyn};
    if (sx_kernel_call(k, user_load_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        return -1;
    }
    return rc;
}

/* On the kernel thread, in the user's session: the old file deleted, a new private one made and
 * written; as user_save_call in keyboard_setting.c. */
static int user_save_call(void *arg)
{
    const UserJob *j = arg;
    char text[SX_DESKTOP_SETTING_MAX];
    char spec[80];
    char path[1024];
    (void)snprintf(spec, sizeof spec, "(%s)" SETTING_NAME ":" SETTING_TYPE, j->user);
    const int n = sx_desktop_user_format(j->in, text, sizeof text);
    if (n < 0)
    {
        (void)snprintf(j->why, j->whyn, "%s: the setting is too long", spec);
        return -1;
    }
    if (n == 0)
    {
        /* Nothing to keep: no file is the built-in colours. */
        char name[64];
        struct stat st;
        (void)snprintf(name, sizeof name, "(%s)" SETTING_NAME, j->user);
        if (mon_translate_path(name, SETTING_TYPE, path, sizeof path) != 0 || stat(path, &st) != 0)
        {
            return 0;
        }
    }
    int made = (n == 0) ? MON_FILE_CREATE_EXISTS
                        : mon_file_create_private(j->user, SETTING_NAME, SETTING_TYPE, path,
                                                  sizeof path, j->why, j->whyn);
    if (made == MON_FILE_CREATE_EXISTS)
    {
        char why[256] = "";
        const int del = mon_file_delete(spec, why, sizeof why);
        if (del != 0)
        {
            (void)snprintf(j->why, j->whyn, "%s: the old file could not be deleted (%d) %s", spec,
                           del, why);
            return -1;
        }
        if (n == 0)
        {
            return 0;
        }
        made = mon_file_create_private(j->user, SETTING_NAME, SETTING_TYPE, path, sizeof path,
                                       j->why, j->whyn);
    }
    if (made != 0)
    {
        if (made == MON_FILE_CREATE_EXISTS)
        {
            (void)snprintf(j->why, j->whyn, "%s: it is there again after it was deleted", spec);
        }
        return -1;
    }
    char why[256] = "";
    if (mon_file_host_append(path, 0, (const uint8_t *)text, (size_t)n, why, sizeof why) != 0 ||
        mon_file_host_written(path) != 0)
    {
        (void)snprintf(j->why, j->whyn, "%s: not written: %s", spec, why);
        return -1;
    }
    return 0;
}

int sx_desktop_user_save(SxRunner *r, SxSession *s, const char *user, const SxDesktopUser *u,
                         char *why, size_t whyn)
{
    int rc = -1;
    if (r == NULL || s == NULL || user == NULL || user[0] == '\0' || strlen(user) > 16 ||
        u == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    UserJob j = {user, NULL, u, why, whyn};
    if (sx_session_kernel_call(r, s, user_save_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        return -1;
    }
    return rc;
}
