/*
 * keyboard_setting.c - the keyboard language of the terminal windows (see keyboard_setting.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "keyboard_setting.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

#include "mon_file_table.h"
#include "mon_path.h"
#include <sys/stat.h>
#include "system_file.h"

#define SETTING_NAME "(SYSTEM)KEYBOARD"
#define SETTING_TYPE "SXCF"
#define SETTING      SETTING_NAME ":" SETTING_TYPE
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

/* One line: "LANGUAGE=code" (no blanks, as the system file has always been read), or an ALT key
 * "alt.X = value" (rt_keymap_take). */
static int take_line(const char *spec, char *line, SxKeyboardUser *u, char *why, size_t whyn)
{
    if (strncasecmp(line, "LANGUAGE=", 9) == 0)
    {
        for (int i = 0; i < (int)RT_LANG_COUNT; i++)
        {
            const char *code = rt_keys_language_code((RtLanguage)i);
            if (code != NULL && strcasecmp(line + 9, code) == 0)
            {
                u->language = (RtLanguage)i;
                u->has_language = true;
                return 0;
            }
        }
    }
    char copy[LINE];
    (void)snprintf(copy, sizeof copy, "%s", line);
    char *eq = strchr(copy, '=');
    if (eq != NULL)
    {
        *eq = '\0';
        const char *name = trimmed(copy);
        if (strcasecmp(name, "colours") == 0)
        {
            RtColours colours = u->colours;
            if (rt_colours_take(&colours, trimmed(eq + 1)) == 0)
            {
                u->colours = colours;
                u->has_colours = true;
                return 0;
            }
        }
        else if (rt_keymap_take(&u->keys, name, trimmed(eq + 1)) == 0)
        {
            return 0;
        }
    }
    (void)snprintf(why, whyn, "%s: not a line it can have: %s", spec, line);
    return -1;
}

/* The lines of a file into u, all or nothing. */
static int take_text(const char *spec, const char *text, size_t n, SxKeyboardUser *out, char *why,
                     size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0 || n > SX_KEYBOARD_SETTING_MAX)
    {
        return -1;
    }
    SxKeyboardUser u = *out;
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

int sx_keyboard_setting_text(const char *text, size_t n, RtLanguage *out, char *why, size_t whyn)
{
    if (out == NULL)
    {
        return -1;
    }
    SxKeyboardUser u;
    sx_keyboard_user_defaults(&u);
    u.language = *out;
    if (take_text(SETTING, text, n, &u, why, whyn) != 0)
    {
        return -1;
    }
    *out = u.language;
    return 0;
}

void sx_keyboard_user_defaults(SxKeyboardUser *u)
{
    if (u == NULL)
    {
        return;
    }
    u->language = SX_KEYBOARD_DEFAULT;
    u->has_language = false;
    rt_keymap_defaults(&u->keys);
    rt_colours_defaults(&u->colours);
    u->has_colours = false;
}

void sx_keyboard_user_look(const SxKeyboardUser *u, RtLook *look)
{
    if (u != NULL && look != NULL && u->has_colours)
    {
        rt_colours_apply(&u->colours, look);
    }
}

int sx_keyboard_user_text(const char *text, size_t n, SxKeyboardUser *out, char *why, size_t whyn)
{
    return take_text("KEYBOARD:" SETTING_TYPE, text, n, out, why, whyn);
}

int sx_keyboard_user_format(const SxKeyboardUser *u, char *out, size_t cap)
{
    if (u == NULL || out == NULL || cap == 0)
    {
        return -1;
    }
    size_t used = 0;
    out[0] = '\0';
    if (u->has_language)
    {
        const char *code = rt_keys_language_code(u->language);
        char upper[16];
        size_t i = 0;
        for (; code != NULL && code[i] != '\0' && i + 1 < sizeof upper; i++)
        {
            upper[i] = (char)toupper((unsigned char)code[i]);
        }
        upper[i] = '\0';
        const int w = snprintf(out, cap, "LANGUAGE=%s\r\n", upper);
        if (code == NULL || w < 0 || (size_t)w >= cap)
        {
            out[0] = '\0';
            return -1;
        }
        used = (size_t)w;
    }
    if (u->has_colours)
    {
        char colours[48];
        const int w = snprintf(out + used, cap - used, "colours = %s\r\n",
                               (rt_colours_text(&u->colours, colours, sizeof colours) > 0)
                                   ? colours
                                   : "");
        if (colours[0] == '\0' || w < 0 || (size_t)w >= cap - used)
        {
            out[0] = '\0';
            return -1;
        }
        used += (size_t)w;
    }
    for (int slot = 0; slot < RT_KEYMAP_SLOTS; slot++)
    {
        char line[48];
        if (rt_keymap_line(&u->keys, slot, line, sizeof line) == 0)
        {
            continue; /* the library's key: nothing to write */
        }
        const int w = snprintf(out + used, cap - used, "%s\r\n", line);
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
    RtLanguage *out;
    char *why;
    size_t whyn;
} Job;

static int setting_call(void *arg)
{
    const Job *j = arg;
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_system_file_load(SETTING_NAME, SETTING_TYPE, SX_KEYBOARD_SETTING_MAX, &text,
                                        &n, j->why, j->whyn);
    if (got <= 0)
    {
        return got;
    }
    const int rc = sx_keyboard_setting_text((const char *)text, n, j->out, j->why, j->whyn);
    free(text);
    return rc;
}

int sx_keyboard_setting(SxKernel *k, RtLanguage *out, char *why, size_t whyn)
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

typedef struct
{
    const char *user;
    SxKeyboardUser *out;
    const SxKeyboardUser *in;
    char *why;
    size_t whyn;
} UserJob;

/* On the kernel thread: (USER)KEYBOARD:SXCF read, if it is there and counts. */
static int user_load_call(void *arg)
{
    const UserJob *j = arg;
    char name[64];
    char spec[80];
    (void)snprintf(name, sizeof name, "(%s)KEYBOARD", j->user);
    (void)snprintf(spec, sizeof spec, "%s:%s", name, SETTING_TYPE);
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_user_file_load(j->user, name, SETTING_TYPE, SX_KEYBOARD_SETTING_MAX, &text,
                                      &n, j->why, j->whyn);
    if (got <= 0)
    {
        return got;
    }
    const int rc = take_text(spec, (const char *)text, n, j->out, j->why, j->whyn);
    free(text);
    return rc;
}

int sx_keyboard_user_load(SxKernel *k, const char *user, SxKeyboardUser *out, char *why,
                          size_t whyn)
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
 * written; as save_call in service_file.c. */
static int user_save_call(void *arg)
{
    const UserJob *j = arg;
    char text[SX_KEYBOARD_SETTING_MAX];
    char spec[80];
    char path[1024];
    (void)snprintf(spec, sizeof spec, "(%s)KEYBOARD:%s", j->user, SETTING_TYPE);
    const int n = sx_keyboard_user_format(j->in, text, sizeof text);
    if (n < 0)
    {
        (void)snprintf(j->why, j->whyn, "%s: the setting is too long", spec);
        return -1;
    }
    if (n == 0)
    {
        /* Nothing to keep: no file is the library's keys and the system language. */
        char name[64];
        struct stat st;
        (void)snprintf(name, sizeof name, "(%s)KEYBOARD", j->user);
        if (mon_translate_path(name, SETTING_TYPE, path, sizeof path) != 0 || stat(path, &st) != 0)
        {
            return 0;
        }
    }
    int made = (n == 0) ? MON_FILE_CREATE_EXISTS
                        : mon_file_create_private(j->user, "KEYBOARD", SETTING_TYPE, path,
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
            return 0; /* nothing to keep: no file is the library's keys */
        }
        made = mon_file_create_private(j->user, "KEYBOARD", SETTING_TYPE, path, sizeof path,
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

int sx_keyboard_user_save(SxRunner *r, SxSession *s, const char *user, const SxKeyboardUser *u,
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
