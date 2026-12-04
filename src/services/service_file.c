/*
 * service_file.c - the service record file in <root>/SINTRANX/services (service_file.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "service_file.h"

#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "mon_file_table.h"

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

/*
 * Where the records are: <root>/SINTRANX/services/NAME.SRVC, a host folder beside USERS.JSON
 * (owner, 2026-12-04). It is not a SINTRAN user's folder, so no SINTRAN program sees or
 * changes the records and no LIST-FILES shows them. They used to be SINTRAN files
 * (SYSTEM)NAME:SRVC; open moves any such file here once (move_call).
 */
#define SERVICES_DIR "SINTRANX/services"
#define OLD_FOLDER   "SYSTEM" /* where an older sintranx kept them */

struct SxServiceFiles
{
    SxRunner *runner;
    SxConsole *con; /* the session's console: never shown */
    SxSession *session;
    char dir[1024]; /* <root>/SINTRANX/services */
};

/* "<dir>/NAME.SRVC" into out. 0, or -1 when it does not fit. */
static int record_path(const SxServiceFiles *f, const char *name, char *out, size_t n)
{
    const int w = snprintf(out, n, "%s/%s.%s", f->dir, name, SX_SERVICE_FILE_TYPE);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

/* mkdir -p for <root>/SINTRANX/services. 0, or -1. */
static int make_dir(const char *root, char *dir, size_t n)
{
    char top[1024];
    const int a = snprintf(top, sizeof top, "%s/SINTRANX", root);
    const int b = snprintf(dir, n, "%s/%s", root, SERVICES_DIR);
    if (a < 0 || (size_t)a >= sizeof top || b < 0 || (size_t)b >= n)
    {
        return -1;
    }
    if ((mkdir(top, 0755) != 0 && errno != EEXIST) || (mkdir(dir, 0755) != 0 && errno != EEXIST))
    {
        return -1;
    }
    return 0;
}

/* The whole host file into buf (at most max bytes). Its length, -1 when missing, -2 when it
 * cannot be read or is too long. */
static long read_host(const char *path, char *buf, size_t max)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        return (errno == ENOENT) ? -1 : -2;
    }
    const size_t got = fread(buf, 1, max, fp);
    const int more = fgetc(fp);
    const int bad = ferror(fp);
    (void)fclose(fp);
    return (bad != 0 || more != EOF) ? -2 : (long)got;
}

/* Write the whole file: to NAME.SRVC.new, then renamed over NAME.SRVC. 0, or -1. */
static int write_host(const char *path, const char *text, size_t n)
{
    char tmp[1100];
    const int w = snprintf(tmp, sizeof tmp, "%s.new", path);
    if (w < 0 || (size_t)w >= sizeof tmp)
    {
        return -1;
    }
    FILE *fp = fopen(tmp, "wb");
    if (fp == NULL)
    {
        return -1;
    }
    const size_t put = fwrite(text, 1, n, fp);
    const int closed = fclose(fp);
    if (put != n || closed != 0 || rename(tmp, path) != 0)
    {
        (void)remove(tmp);
        return -1;
    }
    return 0;
}

typedef struct
{
    SxServiceFiles *f;
} MoveJob;

/* On the kernel thread, as SYSTEM: every (SYSTEM)NAME:SRVC an older sintranx made is moved
 * into the services folder (its text copied unless a record of that name is there already),
 * then deleted as a SINTRAN file, so its side file and its pages in USERS.JSON go the SINTRAN
 * way. A file that cannot be moved is left and said in the log. */
static int move_call(void *arg)
{
    const MoveJob *j = arg;
    char folder[1100];
    (void)snprintf(folder, sizeof folder, "%s/%s", sx_runner_root(j->f->runner), OLD_FOLDER);
    DIR *d = opendir(folder);
    if (d == NULL)
    {
        return 0;
    }
    const struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        const char *dot = strchr(e->d_name, '.');
        const size_t len = (dot != NULL) ? (size_t)(dot - e->d_name) : 0;
        if (dot == NULL || len == 0 || len > SX_SERVICE_NAME_MAX ||
            strcasecmp(dot + 1, SX_SERVICE_FILE_TYPE) != 0)
        {
            continue; /* not NAME.SRVC (NAME.SRVC.xat has more after the type) */
        }
        char name[SX_SERVICE_NAME_MAX + 1];
        for (size_t i = 0; i < len; i++)
        {
            name[i] = (char)SDL_toupper(e->d_name[i]);
        }
        name[len] = '\0';
        char from[1400];
        char to[1100];
        char text[SX_SERVICE_FILE_MAX];
        (void)snprintf(from, sizeof from, "%s/%s", folder, e->d_name);
        if (record_path(j->f, name, to, sizeof to) != 0)
        {
            continue;
        }
        const long had = read_host(to, text, sizeof text);
        const long n = (had == -1) ? read_host(from, text, sizeof text) : 0;
        if (had == -1 && (n < 0 || write_host(to, text, (size_t)n) != 0))
        {
            SDL_Log("services: (%s)%s:%s not moved to %s", OLD_FOLDER, name, SX_SERVICE_FILE_TYPE,
                    SERVICES_DIR);
            continue;
        }
        char spec[48];
        char why[256] = "";
        (void)snprintf(spec, sizeof spec, "(%s)%s:%s", OLD_FOLDER, name, SX_SERVICE_FILE_TYPE);
        const int del = mon_file_delete(spec, why, sizeof why);
        if (del != 0)
        {
            SDL_Log("services: %s copied to %s but not deleted (%d) %s", spec, SERVICES_DIR, del,
                    why);
        }
        else
        {
            SDL_Log("services: %s moved to %s/%s.%s", spec, SERVICES_DIR, name,
                    SX_SERVICE_FILE_TYPE);
        }
    }
    (void)closedir(d);
    return 0;
}

SxServiceFiles *sx_service_files_open(SxRunner *r)
{
    if (r == NULL || sx_runner_root(r) == NULL)
    {
        return NULL;
    }
    SxServiceFiles *f = SDL_calloc(1, sizeof *f);
    if (f == NULL)
    {
        return NULL;
    }
    f->runner = r;
    if (make_dir(sx_runner_root(r), f->dir, sizeof f->dir) != 0)
    {
        SDL_Log("services: %s cannot be made under %s", SERVICES_DIR, sx_runner_root(r));
        sx_service_files_close(f);
        return NULL;
    }
    f->con = sx_console_create();
    f->session = (f->con != NULL) ? sx_session_create_plain(r, f->con, SX_SERVICES_ADMIN, 0) : NULL;
    if (f->session == NULL)
    {
        sx_service_files_close(f);
        return NULL;
    }
    MoveJob mj = {f};
    int rc = 0;
    (void)sx_session_kernel_call(r, f->session, move_call, &mj, &rc);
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

int sx_service_files_load(SxServiceFiles *f, const char *name, SxServiceRecord *out, char *why,
                          size_t whyn)
{
    if (f == NULL || name == NULL || out == NULL || why == NULL || whyn == 0 ||
        strlen(name) > SX_SERVICE_NAME_MAX)
    {
        return -1;
    }
    why[0] = '\0';
    char path[1100];
    char text[SX_SERVICE_FILE_MAX];
    if (record_path(f, name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "%s/%s.%s: the path is too long", SERVICES_DIR, name,
                       SX_SERVICE_FILE_TYPE);
        return -1;
    }
    const long n = read_host(path, text, sizeof text);
    if (n == -1)
    {
        return 0;
    }
    SxServiceRecord r = *out;
    char because[256] = "";
    int rc = (n < 0) ? -1 : sx_service_record_text(text, (size_t)n, &r, because, sizeof because);
    if (n < 0)
    {
        (void)snprintf(because, sizeof because, "it cannot be read or is longer than %d bytes",
                       SX_SERVICE_FILE_MAX);
    }
    else if (rc == 0 && strcmp(r.name, name) != 0)
    {
        (void)snprintf(because, sizeof because, "its NAME is %s", r.name);
        rc = -1;
    }
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%s/%s.%s: %s", SERVICES_DIR, name, SX_SERVICE_FILE_TYPE,
                       because);
        return -1;
    }
    *out = r;
    return 1;
}

int sx_service_files_save(SxServiceFiles *f, const SxServiceRecord *r, char *why, size_t whyn)
{
    if (f == NULL || r == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (sx_service_record_check(r, why, whyn) != 0)
    {
        return -1;
    }
    why[0] = '\0';
    char text[SX_SERVICE_FILE_MAX];
    char path[1100];
    const int n = sx_service_record_format(r, text, sizeof text);
    if (n < 0 || record_path(f, r->name, path, sizeof path) != 0)
    {
        (void)snprintf(why, whyn, "%s/%s.%s: the record is too long", SERVICES_DIR, r->name,
                       SX_SERVICE_FILE_TYPE);
        return -1;
    }
    if (write_host(path, text, (size_t)n) != 0)
    {
        (void)snprintf(why, whyn, "%s/%s.%s: not written: %s", SERVICES_DIR, r->name,
                       SX_SERVICE_FILE_TYPE, strerror(errno));
        return -1;
    }
    return 0;
}

int sx_service_files_store(void *ctx, const SxServiceRecord *r, char *why, size_t whyn)
{
    return sx_service_files_save(ctx, r, why, whyn);
}
