/*
 * service_file.c - the service record as a SINTRAN file (service_file.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "service_file.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "mon_file_table.h"
#include "system_file.h"

#define LINE 128

/* The keys of a record, as bits for "seen". */
enum
{
    KEY_NAME = 1u,
    KEY_PROGRAM = 2u,
    KEY_START = 4u,
    KEY_AFTER = 8u
};

/* "NET, PRINT" into r->after: capitals, spaces around a name passed over. 0 or -1. */
static int take_after(const char *value, SxServiceRecord *r)
{
    r->after_count = 0;
    const char *p = value;
    while (*p == ' ')
    {
        p++;
    }
    while (*p != '\0')
    {
        char word[SX_SERVICE_NAME_MAX + 1];
        size_t len = 0;
        for (; *p != ',' && *p != '\0' && *p != ' '; p++)
        {
            if (len >= SX_SERVICE_NAME_MAX)
            {
                return -1;
            }
            word[len++] = (char)SDL_toupper(*p);
        }
        word[len] = '\0';
        while (*p == ' ')
        {
            p++;
        }
        if (len == 0 || r->after_count >= SX_SERVICE_AFTER_MAX || (*p != ',' && *p != '\0'))
        {
            return -1;
        }
        (void)snprintf(r->after[r->after_count++], sizeof r->after[0], "%s", word);
        p += (*p == ',') ? 1 : 0;
        while (*p == ' ')
        {
            p++;
        }
        if (*p == '\0' && p[-1] == ',')
        {
            return -1; /* "A," */
        }
    }
    return 0;
}

/* One line KEY=VALUE into r; seen gets the key's bit. */
static int take_line(const char *line, SxServiceRecord *r, unsigned *seen, char *why, size_t whyn)
{
    static const struct
    {
        const char *key;
        unsigned bit;
    } KEYS[] = {{"NAME", KEY_NAME}, {"PROGRAM", KEY_PROGRAM}, {"START", KEY_START},
                {"AFTER", KEY_AFTER}};
    const char *eq = strchr(line, '=');
    unsigned bit = 0;
    for (size_t i = 0; eq != NULL && i < sizeof KEYS / sizeof KEYS[0]; i++)
    {
        const size_t n = strlen(KEYS[i].key);
        bit = ((size_t)(eq - line) == n && strncasecmp(line, KEYS[i].key, n) == 0) ? KEYS[i].bit
                                                                                     : bit;
    }
    const char *v = (eq != NULL) ? eq + 1 : "";
    bool ok = bit != 0 && (*seen & bit) == 0u;
    if (ok && bit == KEY_NAME)
    {
        ok = strlen(v) <= SX_SERVICE_NAME_MAX && v[0] != '\0';
        for (size_t i = 0; ok && v[i] != '\0'; i++)
        {
            r->name[i] = (char)SDL_toupper(v[i]);
            r->name[i + 1] = '\0';
        }
    }
    else if (ok && bit == KEY_PROGRAM)
    {
        ok = v[0] != '\0' && strlen(v) <= SX_SERVICE_PROGRAM_MAX;
        (void)snprintf(r->program, sizeof r->program, "%s", ok ? v : "");
    }
    else if (ok && bit == KEY_START)
    {
        ok = strcasecmp(v, "BOOT") == 0 || strcasecmp(v, "MANUAL") == 0 ||
             strcasecmp(v, "DISABLED") == 0;
        r->start = (strcasecmp(v, "BOOT") == 0)       ? SX_SERVICE_BOOT
                   : (strcasecmp(v, "DISABLED") == 0) ? SX_SERVICE_DISABLED
                                                      : SX_SERVICE_MANUAL;
    }
    else if (ok && bit == KEY_AFTER)
    {
        ok = take_after(v, r) == 0;
    }
    if (!ok)
    {
        (void)snprintf(why, whyn, "%s: %s", (bit != 0 && (*seen & bit) != 0u) ? "a key twice"
                                            : (bit == 0)                       ? "an unknown key"
                                                                               : "a bad value",
                       line);
        return -1;
    }
    *seen |= bit;
    return 0;
}

int sx_service_record_text(const char *text, size_t n, SxServiceRecord *out, char *why,
                           size_t whyn)
{
    if (text == NULL || out == NULL || why == NULL || whyn == 0 || n > SX_SERVICE_FILE_MAX)
    {
        return -1;
    }
    SxServiceRecord r = {.start = SX_SERVICE_MANUAL};
    (void)snprintf(r.what, sizeof r.what, "%s", out->what);
    unsigned seen = 0;
    char line[LINE];
    size_t len = 0;
    for (size_t i = 0; i <= n; i++)
    {
        const char c = (i < n) ? (char)((unsigned char)text[i] & 0x7Fu) : '\n'; /* parity off */
        if (c != '\r' && c != '\n')
        {
            if (c < ' ' || c > '~' || len + 1 >= sizeof line)
            {
                (void)snprintf(why, whyn, "a line is too long or not text");
                return -1;
            }
            line[len++] = c;
            continue;
        }
        line[len] = '\0';
        if (len != 0 && take_line(line, &r, &seen, why, whyn) != 0)
        {
            return -1;
        }
        len = 0;
    }
    if ((seen & (KEY_NAME | KEY_PROGRAM)) != (KEY_NAME | KEY_PROGRAM))
    {
        (void)snprintf(why, whyn, "%s is missing", ((seen & KEY_NAME) == 0u) ? "NAME" : "PROGRAM");
        return -1;
    }
    /* The record's own rules (name, AFTER not itself, none twice); what may still be empty. */
    if (r.what[0] == '\0')
    {
        (void)snprintf(r.what, sizeof r.what, "%s", r.name);
    }
    if (sx_service_record_check(&r, why, whyn) != 0)
    {
        return -1;
    }
    (void)snprintf(r.what, sizeof r.what, "%s", out->what);
    *out = r;
    return 0;
}

int sx_service_record_format(const SxServiceRecord *r, char *text, size_t n)
{
    if (r == NULL || text == NULL || n == 0)
    {
        return -1;
    }
    char after[SX_SERVICE_AFTER_MAX * (SX_SERVICE_NAME_MAX + 1) + 1] = "";
    size_t used = 0;
    for (size_t i = 0; i < r->after_count && i < SX_SERVICE_AFTER_MAX; i++)
    {
        const int w = snprintf(after + used, sizeof after - used, "%s%s", (i > 0) ? "," : "",
                               r->after[i]);
        used = (w > 0 && (size_t)w < sizeof after - used) ? used + (size_t)w : used;
    }
    const char *start = (r->start == SX_SERVICE_BOOT)       ? "BOOT"
                        : (r->start == SX_SERVICE_DISABLED) ? "DISABLED"
                                                            : "MANUAL";
    const int w = snprintf(text, n, "NAME=%s\r\nPROGRAM=%s\r\nSTART=%s\r\nAFTER=%s\r\n", r->name,
                           r->program, start, after);
    return (w < 0 || (size_t)w >= n) ? -1 : w;
}

/* ---- the files ---- */

struct SxServiceFiles
{
    SxRunner *runner;
    SxConsole *con; /* the session's console: never shown */
    SxSession *session;
};

SxServiceFiles *sx_service_files_open(SxRunner *r)
{
    if (r == NULL)
    {
        return NULL;
    }
    SxServiceFiles *f = SDL_calloc(1, sizeof *f);
    if (f == NULL)
    {
        return NULL;
    }
    f->runner = r;
    f->con = sx_console_create();
    f->session = (f->con != NULL) ? sx_session_create_plain(r, f->con, SX_SERVICES_ADMIN, 0) : NULL;
    if (f->session == NULL)
    {
        sx_service_files_close(f);
        return NULL;
    }
    return f;
}

void sx_service_files_close(SxServiceFiles *f)
{
    if (f == NULL)
    {
        return;
    }
    if (f->con != NULL)
    {
        sx_console_close(f->con);
    }
    if (f->session != NULL)
    {
        sx_session_destroy(f->runner, f->session);
    }
    sx_console_destroy(f->con);
    SDL_free(f);
}

typedef struct
{
    const char *name;
    SxServiceRecord *out;
    const SxServiceRecord *in;
    char *why;
    size_t whyn;
} Job;

static int load_call(void *arg)
{
    const Job *j = arg;
    char spec[32];
    (void)snprintf(spec, sizeof spec, "(SYSTEM)%s", j->name);
    uint8_t *text = NULL;
    size_t n = 0;
    const int got = sx_system_file_load(spec, SX_SERVICE_FILE_TYPE, SX_SERVICE_FILE_MAX, &text, &n,
                                        j->why, j->whyn);
    if (got <= 0)
    {
        return got;
    }
    SxServiceRecord r = *j->out;
    char why[256] = "";
    int rc = sx_service_record_text((const char *)text, n, &r, why, sizeof why);
    free(text);
    if (rc == 0 && strcmp(r.name, j->name) != 0)
    {
        (void)snprintf(why, sizeof why, "its NAME is %s", r.name);
        rc = -1;
    }
    if (rc != 0)
    {
        (void)snprintf(j->why, j->whyn, "%s:%s: %s", spec, SX_SERVICE_FILE_TYPE, why);
        return -1;
    }
    *j->out = r;
    return 1;
}

int sx_service_files_load(SxServiceFiles *f, const char *name, SxServiceRecord *out, char *why,
                          size_t whyn)
{
    int rc = -1;
    if (f == NULL || name == NULL || out == NULL || why == NULL || whyn == 0 ||
        strlen(name) > SX_SERVICE_NAME_MAX)
    {
        return -1;
    }
    why[0] = '\0';
    Job j = {name, out, NULL, why, whyn};
    if (sx_session_kernel_call(f->runner, f->session, load_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        return -1;
    }
    return rc;
}

/* On the kernel thread, as SYSTEM: the old file deleted, a new private one made and written. */
static int save_call(void *arg)
{
    const Job *j = arg;
    const SxServiceRecord *r = j->in;
    char text[SX_SERVICE_FILE_MAX];
    const int n = sx_service_record_format(r, text, sizeof text);
    char path[1024];
    char spec[40];
    (void)snprintf(spec, sizeof spec, "(SYSTEM)%s:%s", r->name, SX_SERVICE_FILE_TYPE);
    if (n < 0)
    {
        (void)snprintf(j->why, j->whyn, "%s: the record is too long", spec);
        return -1;
    }
    int made = mon_file_create_private(SX_SERVICES_ADMIN, r->name, SX_SERVICE_FILE_TYPE, path,
                                       sizeof path, j->why, j->whyn);
    if (made == MON_FILE_CREATE_EXISTS)
    {
        char why[256] = "";
        const int del = mon_file_delete(spec, why, sizeof why);
        if (del != 0)
        {
            (void)snprintf(j->why, j->whyn, "%s: the old record could not be deleted (%d) %s",
                           spec, del, why);
            return -1;
        }
        made = mon_file_create_private(SX_SERVICES_ADMIN, r->name, SX_SERVICE_FILE_TYPE, path,
                                       sizeof path, j->why, j->whyn);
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

int sx_service_files_save(SxServiceFiles *f, const SxServiceRecord *r, char *why, size_t whyn)
{
    int rc = -1;
    if (f == NULL || r == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (sx_service_record_check(r, why, whyn) != 0)
    {
        return -1;
    }
    why[0] = '\0';
    Job j = {r->name, NULL, r, why, whyn};
    if (sx_session_kernel_call(f->runner, f->session, save_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        return -1;
    }
    return rc;
}

int sx_service_files_store(void *ctx, const SxServiceRecord *r, char *why, size_t whyn)
{
    return sx_service_files_save(ctx, r, why, whyn);
}
