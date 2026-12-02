/*
 * nativetext.c - text files for a native program (see nativetext.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Every *_call function and what it calls runs on the kernel thread with the caller's session
 * served.
 */
#include "nativetext.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "mon_config.h"
#include "mon_error_text.h"
#include "mon_errors.h"
#include "mon_file_table.h"
#include "mon_path.h"

#define DEFAULT_TYPE "SYMB"

typedef struct
{
    const char *spec;
    size_t max_bytes; /* open: the most a file is read of */
    SxNativeText *f;
    const uint8_t *bytes; /* save, create: what to write */
    size_t size;
    bool exists;
    bool flagged; /* open: the file has the flag ndfs.parity */
    char why[SX_NATIVE_WHY_MAX];
} TextJob;

/* SINTRAN's number for what mon_file_open_ex answers, as 50B maps it; 0: not an answer of
 * SINTRAN's, why gets the case by name. */
static int open_error(int answer, char *why, size_t whyn)
{
    switch (answer)
    {
    case -46:
        return MON_ERR_NO_SUCH_FILE_NAME;
    case -47:
        return MON_ERR_AMBIGUOUS_FILE_NAME;
    case -54:
        return MON_ERR_FILE_ALREADY_OPEN;
    case -55:
        return MON_ERR_TOO_MANY_MASS_STORAGE;
    case -62:
        return MON_ERR_FILE_ALREADY_EXISTS;
    case -78:
        return MON_ERR_OPEN_FOR_WRITE_BY_YOU;
    case MON_OPEN_NOT_PLAIN:
        (void)snprintf(why, whyn, "not a plain file on the host");
        return 0;
    case MON_OPEN_PARITY_FLAG_BAD:
        (void)snprintf(why, whyn, "the file is flagged ndfs.parity but holds a byte with bit 7 "
                                  "set");
        return 0;
    case MON_OPEN_SIDE_FILE_BAD:
        (void)snprintf(why, whyn, "the file's .xat side file or USERS.JSON cannot be used");
        return 0;
    default:
        break;
    }
    const int refused = MON_OPEN_NO_RIGHT_BASE - answer;
    if (refused > 0 && refused <= 0377)
    {
        return refused;
    }
    (void)snprintf(why, whyn, "this open was not measured on SINTRAN III (file layer %d)", answer);
    return 0;
}

static void say_open_error(int answer, char *why, size_t whyn)
{
    const int code = open_error(answer, why, whyn);
    if (code != 0)
    {
        char text[MON_ERROR_TEXT_MAX];
        (void)snprintf(why, whyn, "%s", mon_error_text((uint32_t)code, text, sizeof text));
    }
}

/* Open a checked (USER)NAME:TYPE, quotes round it for a new file. The file number; 0 refused. */
static int open_file(const char *spec, uint8_t access, char *why, size_t whyn)
{
    const int number = mon_file_open_ex(spec, DEFAULT_TYPE, access, 0);
    if (number < 0)
    {
        say_open_error(number, why, whyn);
        return 0;
    }
    if (number < FILE_NUMBER_MIN || number > FILE_NUMBER_MAX)
    {
        mon_file_table_close_terminal(); /* file number 1: the name was TERMINAL */
        (void)snprintf(why, whyn, "the terminal is not a file to edit");
        return 0;
    }
    return number;
}

/* (USER)NAME:TYPE checked and made whole; own gets whether it is the session user's. */
static int whole_spec(const char *spec, char out[SX_NATIVE_SPEC_MAX], bool *own, char *why,
                      size_t whyn)
{
    SintranFileName name;
    char text[MON_ERROR_TEXT_MAX];
    const int st = mon_check_sintran_name(spec, &name, why, whyn);
    if (st > 0)
    {
        (void)snprintf(why, whyn, "%s", mon_error_text((uint32_t)st, text, sizeof text));
    }
    if (st != 0)
    {
        return -1;
    }
    const char *me = mon_config_get_current_user();
    const char *user = (name.user[0] != '\0') ? name.user : me;
    /* The file layer deletes a SCRATCH file when it is closed. */
    if (SDL_strcasecmp(user, "SCRATCH") == 0 || SDL_strncasecmp(name.name, "SCRATCH-", 8) == 0)
    {
        (void)snprintf(why, whyn, "a scratch file is not opened for editing");
        return -1;
    }
    if (name.version != 0)
    {
        (void)snprintf(why, whyn, "a file version in the name is not built");
        return -1;
    }
    *own = SDL_strcasecmp(user, me) == 0;
    (void)snprintf(out, SX_NATIVE_SPEC_MAX, "(%s)%s:%s", user, name.name,
                   (name.type[0] != '\0') ? name.type : DEFAULT_TYPE);
    return 0;
}

/* The stored name of an open file: its host path ends in USER/NAME.TYPE. */
static int stored_spec(const OpenFileEntry *e, char out[SX_NATIVE_SPEC_MAX])
{
    char path[sizeof e->host_path];
    (void)snprintf(path, sizeof path, "%s", e->host_path);
    for (char *p = path; *p != '\0'; p++)
    {
        *p = (*p == '\\') ? '/' : *p;
    }
    char *base = strrchr(path, '/');
    if (base == NULL)
    {
        return -1;
    }
    *base++ = '\0';
    char *dir = strrchr(path, '/');
    dir = (dir != NULL) ? dir + 1 : path;
    char *dot = strrchr(base, '.');
    if (dot == NULL || *dir == '\0')
    {
        return -1;
    }
    *dot = '\0';
    const int n = snprintf(out, SX_NATIVE_SPEC_MAX, "(%s)%s:%s", dir, base, dot + 1);
    return (n > 0 && n < SX_NATIVE_SPEC_MAX) ? 0 : -1;
}

/* All the bytes of an open file (SDL_malloc, never NULL on success). */
static int read_all(int number, size_t max, uint8_t **bytes, size_t *size, char *why, size_t whyn)
{
    OpenFileEntry *e = mon_file_table_get(number);
    uint32_t have = 0;
    char text[MON_ERROR_TEXT_MAX];
    int code = (e != NULL) ? mon_file_size(e, &have) : MON_ERR_FILE_NOT_OPEN;
    if (code == 0 && have > max)
    {
        (void)snprintf(why, whyn, "the file is %lu bytes; the editor takes %zu",
                       (unsigned long)have, max);
        return -1;
    }
    uint8_t *b = (code == 0) ? SDL_malloc((size_t)have + 1) : NULL;
    uint32_t got = 0;
    if (b != NULL && have > 0)
    {
        code = mon_file_read_at(e, 0, SINTRAN_PAGE_SIZE, b, have, &got);
    }
    if (b == NULL || code != 0 || got != have)
    {
        SDL_free(b);
        (void)snprintf(why, whyn, "%s",
                       (code != 0) ? mon_error_text((uint32_t)code, text, sizeof text)
                                   : "the file could not be read whole");
        return -1;
    }
    *bytes = b;
    *size = have;
    return 0;
}

static int open_call(void *arg)
{
    TextJob *j = arg;
    char spec[SX_NATIVE_SPEC_MAX];
    bool own = false;
    if (whole_spec(j->spec, spec, &own, j->why, sizeof j->why) != 0)
    {
        return -1;
    }
    j->f->number = open_file(spec, ACCESS_RAND_RDWR, j->why, sizeof j->why);
    if (j->f->number == 0)
    {
        return -1;
    }
    j->flagged = mon_file_table_get(j->f->number)->parity_flag != 0;
    if (stored_spec(mon_file_table_get(j->f->number), j->f->spec) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, "the stored file has no NAME:TYPE");
    }
    else if (read_all(j->f->number, j->max_bytes, &j->f->bytes, &j->f->size, j->why,
                      sizeof j->why) == 0)
    {
        return 0;
    }
    (void)mon_file_close(j->f->number);
    j->f->number = 0;
    return -1;
}

/* Write bytes as the whole of a file: a sequential-write open, whose close sets the length. */
static int write_whole(const char *spec, const uint8_t *bytes, size_t size, char *why, size_t whyn)
{
    const int number = open_file(spec, ACCESS_SEQ_WRITE, why, whyn);
    if (number == 0)
    {
        return -1;
    }
    OpenFileEntry *e = mon_file_table_get(number);
    const size_t done = mon_file_host_write(e, bytes, size);
    e->current_position += (uint32_t)done;
    mon_file_note_write(e);
    (void)mon_file_close(number);
    if (done != size)
    {
        char text[MON_ERROR_TEXT_MAX];
        (void)snprintf(why, whyn, "%s",
                       mon_error_text(MON_ERR_TRANSFER_ERROR, text, sizeof text));
        return -1;
    }
    return 0;
}

/* Open again for editing; true when the file holds exactly these bytes. */
static bool holds(SxNativeText *f, const uint8_t *bytes, size_t size, char *why, size_t whyn)
{
    f->number = open_file(f->spec, ACCESS_RAND_RDWR, why, whyn);
    if (f->number == 0)
    {
        return false;
    }
    uint8_t *now = NULL;
    size_t now_size = 0;
    const bool same = read_all(f->number, UINT32_MAX, &now, &now_size, why, whyn) == 0 &&
                      now_size == size && memcmp(now, bytes, size) == 0;
    SDL_free(now);
    return same;
}

/* After a failed write: the old bytes back. why already has the reason and gets the outcome. */
static void put_back(SxNativeText *f, char *why, size_t whyn)
{
    char second[SX_NATIVE_WHY_MAX] = "";
    if (f->number != 0)
    {
        (void)mon_file_close(f->number);
        f->number = 0;
    }
    const bool ok = write_whole(f->spec, f->bytes, f->size, second, sizeof second) == 0;
    const bool back = holds(f, f->bytes, f->size, second, sizeof second) && ok;
    const size_t have = strlen(why);
    (void)snprintf(why + have, whyn - have, "%s",
                   back ? "; the old text was put back" : "; THE OLD TEXT COULD NOT BE PUT BACK");
}

static int save_call(void *arg)
{
    TextJob *j = arg;
    SxNativeText *f = j->f;
    uint8_t *now = NULL;
    size_t now_size = 0;
    if (read_all(f->number, UINT32_MAX, &now, &now_size, j->why, sizeof j->why) != 0)
    {
        return -1;
    }
    const bool same = now_size == f->size && memcmp(now, f->bytes, f->size) == 0;
    SDL_free(now);
    if (!same)
    {
        (void)snprintf(j->why, sizeof j->why, "the file was changed by another program since it "
                                              "was opened; not saved");
        return -1;
    }
    (void)mon_file_close(f->number);
    f->number = 0;
    if (write_whole(f->spec, j->bytes, j->size, j->why, sizeof j->why) != 0)
    {
        put_back(f, j->why, sizeof j->why);
        return -1;
    }
    j->why[0] = '\0';
    if (!holds(f, j->bytes, j->size, j->why, sizeof j->why))
    {
        if (j->why[0] == '\0')
        {
            (void)snprintf(j->why, sizeof j->why, "the file does not hold what was written");
        }
        put_back(f, j->why, sizeof j->why);
        return -1;
    }
    return 0;
}

static int create_call(void *arg)
{
    TextJob *j = arg;
    char quoted[SX_NATIVE_SPEC_MAX + 2];
    bool own = false;
    if (whole_spec(j->spec, j->f->spec, &own, j->why, sizeof j->why) != 0)
    {
        return -1;
    }
    if (!own)
    {
        (void)snprintf(j->why, sizeof j->why, "a new file in another user's directory: what "
                                              "SINTRAN III answers is not measured");
        return -1;
    }
    (void)snprintf(quoted, sizeof quoted, "\"%s\"", j->f->spec);
    const int number = mon_file_open_ex(quoted, DEFAULT_TYPE, ACCESS_SEQ_WRITE, 0);
    if (number < 0)
    {
        j->exists = number == -62;
        say_open_error(number, j->why, sizeof j->why);
        return -1;
    }
    OpenFileEntry *e = mon_file_table_get(number);
    const size_t done = (e != NULL) ? mon_file_host_write(e, j->bytes, j->size) : 0;
    if (e != NULL)
    {
        e->current_position += (uint32_t)done;
        mon_file_note_write(e);
    }
    (void)mon_file_close(number);
    j->why[0] = '\0';
    if (!holds(j->f, j->bytes, j->size, j->why, sizeof j->why))
    {
        if (j->why[0] == '\0')
        {
            (void)snprintf(j->why, sizeof j->why, "the new file does not hold what was written");
        }
        return -1;
    }
    return 0;
}

static int close_call(void *arg)
{
    const TextJob *j = arg;
    return mon_file_close(j->f->number);
}

/* Run a job; why gets its reason. */
static int run_job(SxNative *n, int (*call)(void *), TextJob *j, char *why)
{
    const int rc = sx_native_job(n, call, j);
    if (rc != 0)
    {
        (void)snprintf(why, SX_NATIVE_WHY_MAX, "%s",
                       (j->why[0] != '\0') ? j->why : "the kernel did not answer");
        return -1;
    }
    why[0] = '\0';
    return 0;
}

int sx_native_text_open(SxNative *n, const char *spec, size_t max, SxNativeText *f,
                        uint8_t **text, size_t *length, char why[SX_NATIVE_WHY_MAX])
{
    if (n == NULL || spec == NULL || f == NULL || text == NULL || length == NULL || why == NULL)
    {
        return -1;
    }
    memset(f, 0, sizeof *f);
    /* A line end is one or two bytes in the file and one in the text. */
    TextJob j = {.spec = spec, .max_bytes = max * 2, .f = f};
    if (run_job(n, open_call, &j, why) != 0)
    {
        return -1;
    }
    if (sx_text_decode(f->bytes, f->size, j.flagged, max, &f->form, text, length, why,
                       SX_NATIVE_WHY_MAX) != 0)
    {
        sx_native_text_close(n, f);
        return -1;
    }
    return 0;
}

int sx_native_text_save(SxNative *n, SxNativeText *f, const uint8_t *text, size_t length,
                        char why[SX_NATIVE_WHY_MAX])
{
    if (n == NULL || f == NULL || why == NULL)
    {
        return -1;
    }
    if (f->number == 0)
    {
        (void)snprintf(why, SX_NATIVE_WHY_MAX, "the file is not open");
        return -1;
    }
    uint8_t *bytes = NULL;
    size_t size = 0;
    if (sx_text_encode(text, length, f->form, &bytes, &size, why, SX_NATIVE_WHY_MAX) != 0)
    {
        return -1;
    }
    TextJob j = {.f = f, .bytes = bytes, .size = size};
    if (run_job(n, save_call, &j, why) != 0)
    {
        SDL_free(bytes);
        return -1;
    }
    SDL_free(f->bytes);
    f->bytes = bytes;
    f->size = size;
    return 0;
}

int sx_native_text_create(SxNative *n, const char *spec, const uint8_t *text, size_t length,
                          SxNativeText *f, bool *exists, char why[SX_NATIVE_WHY_MAX])
{
    if (n == NULL || spec == NULL || f == NULL || exists == NULL || why == NULL)
    {
        return -1;
    }
    memset(f, 0, sizeof *f);
    *exists = false;
    f->form = sx_text_form_new();
    uint8_t *bytes = NULL;
    size_t size = 0;
    if (sx_text_encode(text, length, f->form, &bytes, &size, why, SX_NATIVE_WHY_MAX) != 0)
    {
        return -1;
    }
    TextJob j = {.spec = spec, .f = f, .bytes = bytes, .size = size};
    const int rc = run_job(n, create_call, &j, why);
    *exists = j.exists;
    f->bytes = bytes;
    f->size = size;
    if (rc != 0)
    {
        sx_native_text_close(n, f);
    }
    return rc;
}

void sx_native_text_close(SxNative *n, SxNativeText *f)
{
    if (n == NULL || f == NULL)
    {
        return;
    }
    if (f->number != 0)
    {
        TextJob j = {.f = f};
        (void)sx_native_job(n, close_call, &j); /* the session's end closes what is left */
    }
    SDL_free(f->bytes);
    memset(f, 0, sizeof *f);
}
