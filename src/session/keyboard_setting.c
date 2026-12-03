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

#include "system_file.h"

#define SETTING_NAME "(SYSTEM)KEYBOARD"
#define SETTING_TYPE "SXCF"
#define SETTING      SETTING_NAME ":" SETTING_TYPE
#define LINE         128

/* One line "NAME=VALUE" into lang. */
static int take_line(const char *line, RtLanguage *lang, char *why, size_t whyn)
{
    if (strncasecmp(line, "LANGUAGE=", 9) == 0)
    {
        for (int i = 0; i < (int)RT_LANG_COUNT; i++)
        {
            const char *code = rt_keys_language_code((RtLanguage)i);
            if (code != NULL && strcasecmp(line + 9, code) == 0)
            {
                *lang = (RtLanguage)i;
                return 0;
            }
        }
    }
    (void)snprintf(why, whyn, "%s: not a line it can have: %s", SETTING, line);
    return -1;
}

int sx_keyboard_setting_text(const char *text, size_t n, RtLanguage *out, char *why, size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0 || n > SX_KEYBOARD_SETTING_MAX)
    {
        return -1;
    }
    RtLanguage lang = *out;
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
        if (len != 0 && take_line(line, &lang, why, whyn) != 0)
        {
            return -1;
        }
        len = 0;
    }
    *out = lang;
    return 0;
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
