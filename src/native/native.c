/*
 * native.c - the native program door into the SINTRAN kernel (see native.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Every *_call function below runs on the kernel thread with the caller's session served
 * (sx_session_kernel_call), and writes only into the job's own buffers.
 */
#include "native.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "mon_config.h"
#include "mon_file_rights.h"
#include "mon_file_table.h"
#include "mon_path.h"

struct SxNative
{
    SxRunner *runner;
    SxSession *session;
};

SxNative *sx_native_open(SxRunner *r, SxSession *s)
{
    if (r == NULL || s == NULL)
    {
        return NULL;
    }
    SxNative *n = SDL_calloc(1, sizeof *n);
    if (n == NULL)
    {
        return NULL;
    }
    n->runner = r;
    n->session = s;
    return n;
}

void sx_native_close(SxNative *n)
{
    SDL_free(n);
}

static int bad_args(char *why, size_t whyn)
{
    if (why != NULL && whyn > 0)
    {
        (void)snprintf(why, whyn, "a required argument is missing");
    }
    return -1;
}

/* A user name in capitals, as ndmonlib keeps them; -1 when it is empty or too long. */
static int upper_user(const char *user, char out[SX_NATIVE_USER_MAX])
{
    const size_t len = strlen(user);
    if (len == 0 || len > SINTRAN_MAX_USER)
    {
        return -1;
    }
    for (size_t i = 0; i <= len; i++)
    {
        out[i] = (char)toupper((unsigned char)user[i]);
    }
    return 0;
}

int sx_native_job(SxNative *n, int (*call)(void *), void *arg)
{
    int rc = -1;
    if (n == NULL || call == NULL ||
        sx_session_kernel_call(n->runner, n->session, call, arg, &rc) != 0)
    {
        return -1;
    }
    return rc;
}

/* ---- users ---- */

typedef struct
{
    char (*names)[SX_NATIVE_USER_MAX];
    size_t max;
    size_t count;
} UsersJob;

static int users_call(void *arg)
{
    UsersJob *j = arg;
    char name[SX_NATIVE_USER_MAX];
    size_t i = 0;
    while (mon_config_get_user_at(i, name, sizeof name) == 1)
    {
        if (i < j->max)
        {
            (void)snprintf(j->names[i], SX_NATIVE_USER_MAX, "%s", name);
        }
        i++;
    }
    j->count = i;
    return 0;
}

int sx_native_users(SxNative *n, char (*names)[SX_NATIVE_USER_MAX], size_t max, size_t *count,
                    char *why, size_t whyn)
{
    if (n == NULL || names == NULL || count == NULL || why == NULL || whyn == 0)
    {
        return bad_args(why, whyn);
    }
    why[0] = '\0';
    UsersJob j = {names, max, 0};
    int rc = -1;
    if (sx_session_kernel_call(n->runner, n->session, users_call, &j, &rc) != 0 || rc != 0)
    {
        (void)snprintf(why, whyn, "the kernel did not answer");
        return -1;
    }
    *count = j.count;
    return 0;
}

/* ---- files ---- */

typedef struct
{
    char user[SX_NATIVE_USER_MAX];
    SxNativeFile *out;
    size_t max;
    size_t count;
    char why[256];
} FilesJob;

static int files_call(void *arg)
{
    FilesJob *j = arg;
    MonFileListEntry *list = SDL_calloc(j->max, sizeof *list);
    if (list == NULL)
    {
        (void)snprintf(j->why, sizeof j->why, "out of memory");
        return -1;
    }
    size_t got = 0;
    const int rc =
        mon_file_list(j->user, "", "", list, j->max, &got, j->why, sizeof j->why);
    if (rc == 0)
    {
        for (size_t i = 0; i < got; i++)
        {
            (void)snprintf(j->out[i].name_type, sizeof j->out[i].name_type, "%s",
                           list[i].name_type);
            j->out[i].object_index = list[i].object_index;
        }
        j->count = got;
    }
    SDL_free(list);
    return (rc == 0) ? 0 : -1;
}

int sx_native_files(SxNative *n, const char *user, SxNativeFile *out, size_t max,
                    size_t *count, char *why, size_t whyn)
{
    if (n == NULL || user == NULL || out == NULL || count == NULL || why == NULL || whyn == 0 ||
        max == 0)
    {
        return bad_args(why, whyn);
    }
    why[0] = '\0';
    *count = 0;
    FilesJob *j = SDL_calloc(1, sizeof *j);
    if (j == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    if (upper_user(user, j->user) != 0)
    {
        SDL_free(j);
        (void)snprintf(why, whyn, "user name '%s': empty or too long", user);
        return -1;
    }
    j->out = out;
    j->max = max;
    int rc = -1;
    if (sx_session_kernel_call(n->runner, n->session, files_call, j, &rc) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, "the kernel did not answer");
    }
    else if (rc == 0)
    {
        *count = j->count;
    }
    if (rc != 0)
    {
        (void)snprintf(why, whyn, "%s", j->why);
    }
    SDL_free(j);
    return (rc == 0) ? 0 : -1;
}

/* ---- one file's rights ---- */

typedef struct
{
    char user[SX_NATIVE_USER_MAX];
    char name[SX_NATIVE_FILE_MAX];
    char type[SX_NATIVE_FILE_MAX];
    SxNativeRights out;
    char why[512]; /* room for (USER)NAME:TYPE at their longest and the reason */
} RightsJob;

static int rights_call(void *arg)
{
    RightsJob *j = arg;
    char spec[SX_NATIVE_USER_MAX + SX_NATIVE_FILE_MAX + 4];
    char host[1024];
    (void)snprintf(spec, sizeof spec, "(%s)%s", j->user, j->name);
    if (mon_translate_path(spec, j->type, host, sizeof host) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, "(%s)%s:%s does not fit a host path", j->user,
                       j->name, j->type);
        return -1;
    }
    if (mon_rights_of_file(host, &j->out.word, j->out.owner, sizeof j->out.owner, j->why,
                           sizeof j->why) != 0 ||
        mon_rights_for_user(host, mon_config_get_current_user(), &j->out.tier, j->why,
                            sizeof j->why) != 0)
    {
        return -1;
    }
    /* What a listing leaves out (another user's file without read access, mon_file_list) is
     * not shown here either. */
    if (SDL_strcasecmp(j->user, mon_config_get_current_user()) != 0 &&
        (j->out.tier & MON_RIGHT_R) == 0)
    {
        (void)snprintf(j->why, sizeof j->why, "(%s)%s:%s: no read access for %s", j->user,
                       j->name, j->type, mon_config_get_current_user());
        return -1;
    }
    return 0;
}

int sx_native_file_rights(SxNative *n, const char *user, const char *name_type,
                          SxNativeRights *out, char *why, size_t whyn)
{
    if (n == NULL || user == NULL || name_type == NULL || out == NULL || why == NULL ||
        whyn == 0)
    {
        return bad_args(why, whyn);
    }
    why[0] = '\0';
    RightsJob *j = SDL_calloc(1, sizeof *j);
    if (j == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    const char *colon = strchr(name_type, ':');
    const size_t nlen = (colon != NULL) ? (size_t)(colon - name_type) : 0;
    if (upper_user(user, j->user) != 0 || colon == NULL || nlen == 0 ||
        nlen >= sizeof j->name || strlen(colon + 1) >= sizeof j->type)
    {
        SDL_free(j);
        (void)snprintf(why, whyn, "'(%s)%s' is not a (USER)NAME:TYPE", user, name_type);
        return -1;
    }
    memcpy(j->name, name_type, nlen);
    j->name[nlen] = '\0';
    (void)snprintf(j->type, sizeof j->type, "%s", colon + 1);
    int rc = -1;
    if (sx_session_kernel_call(n->runner, n->session, rights_call, j, &rc) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, "the kernel did not answer");
    }
    if (rc == 0)
    {
        *out = j->out;
    }
    else
    {
        (void)snprintf(why, whyn, "%s", j->why);
    }
    SDL_free(j);
    return (rc == 0) ? 0 : -1;
}

/* ---- one file's facts ---- */

typedef struct
{
    char user[SX_NATIVE_USER_MAX];
    char name_type[SX_NATIVE_FILE_MAX];
    SxNativeInfo out;
    int code;
    char why[256];
} InfoJob;

static void copy_fact(SxNativeFact *to, const MonFileFact *from)
{
    to->state = (SxFactState)from->state;
    to->value = from->value;
    (void)snprintf(to->why, sizeof to->why, "%s", (from->why != NULL) ? from->why : "");
}

static int info_call(void *arg)
{
    InfoJob *j = arg;
    MonFileInfo info;
    memset(&info, 0, sizeof info);
    j->code = mon_file_info(j->user, j->name_type, &info, j->why, sizeof j->why);
    if (j->code != 0)
    {
        return -1;
    }
    j->out.object_index = info.object_index;
    j->out.version = info.version;
    copy_fact(&j->out.bytes, &info.bytes);
    copy_fact(&j->out.pages, &info.pages);
    copy_fact(&j->out.created, &info.created);
    copy_fact(&j->out.last_read, &info.last_read);
    copy_fact(&j->out.last_written, &info.last_written);
    copy_fact(&j->out.times_opened, &info.times_opened);
    return 0;
}

int sx_native_file_info(SxNative *n, const char *user, const char *name_type, SxNativeInfo *out,
                        char *why, size_t whyn)
{
    if (n == NULL || user == NULL || name_type == NULL || out == NULL || why == NULL ||
        whyn == 0)
    {
        return bad_args(why, whyn);
    }
    why[0] = '\0';
    InfoJob *j = SDL_calloc(1, sizeof *j);
    if (j == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return -1;
    }
    if (upper_user(user, j->user) != 0 || strlen(name_type) >= sizeof j->name_type)
    {
        SDL_free(j);
        (void)snprintf(why, whyn, "'(%s)%s' is not a (USER)NAME:TYPE", user, name_type);
        return -1;
    }
    (void)snprintf(j->name_type, sizeof j->name_type, "%s", name_type);
    int rc = -1;
    if (sx_session_kernel_call(n->runner, n->session, info_call, j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel did not answer");
    }
    else if (rc == 0)
    {
        *out = j->out;
    }
    else if (j->why[0] != '\0')
    {
        (void)snprintf(why, whyn, "%s", j->why);
    }
    else
    {
        /* The SINTRAN error number, octal as the ND tools print it (mon_file_table.h). */
        (void)snprintf(why, whyn, "SINTRAN error %oB", (unsigned)j->code);
    }
    SDL_free(j);
    return (rc == 0) ? 0 : -1;
}

void sx_native_fact_text(const SxNativeFact *f, bool is_date, char *out, size_t size)
{
    if (f == NULL || out == NULL || size == 0)
    {
        return;
    }
    if (f->state == SX_FACT_NEVER)
    {
        (void)snprintf(out, size, "never");
    }
    else if (f->state != SX_FACT_KNOWN)
    {
        (void)snprintf(out, size, "unknown: %s", f->why);
    }
    else if (is_date)
    {
        MonNdDate d;
        mon_nd_date_unpack(f->value, &d);
        (void)snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d", d.year, d.month, d.day,
                       d.hour, d.minute, d.second);
    }
    else
    {
        (void)snprintf(out, size, "%lu", (unsigned long)f->value);
    }
}
