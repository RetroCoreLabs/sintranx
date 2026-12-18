/*
 * sx_discs.c - the disc drives of sintranx and the host file entry (see sx_discs.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "sx_discs.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ndfs/filesystem.h"
#include "ndfs/image_creator.h" /* ndfs_disk_type_get */

/* One drive unit with an image in it. */
typedef struct
{
    bool used;
    char device[32];
    int unit;
    char image[512];
    ndfs_filesystem_t *fs;
    char name[NDFS_NAME_MAX + 1]; /* the directory name on the disc (its master block) */
    bool entered;
    int index;      /* the directory index while entered */
    unsigned order; /* when it was entered: the list is in that order */
} Mount;

/* An open file in a mounted image. The handles ndmonlib gets for these point into this pool; a
 * handle outside it is the built-in's (a host folder's file), passed on unchanged. */
typedef struct
{
    bool used;
    int slot;
    ndfs_file_t *f;
} DiscFile;

#define FILES_MAX 128

static Mount s_mounts[SX_DISC_MOUNTS_MAX];
static DiscFile s_files[FILES_MAX];
static unsigned s_order;

/* The folder ndmonlib puts in front of "<USER>/<NAME>.<TYPE>" for an entered disc: "ndfs:<slot>". */
static const char ROOT_PREFIX[] = "ndfs:";

#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void say(char *why, size_t why_max, const char *text, ...)
{
    if (why != NULL && why_max > 0u)
    {
        va_list ap;
        va_start(ap, text);
        (void)vsnprintf(why, why_max, text, ap);
        va_end(ap);
    }
}

static const MonDirectoryHost *builtin(void)
{
    return mon_host_files_builtin();
}

/* A drive by name: 1 the floppy drive, 2 a hard disc DISC-SCSI-<n> (n from 1), 0 none. */
static int drive_kind(const char *device)
{
    if (strcmp(device, SX_DISC_FLOPPY) == 0)
    {
        return 1;
    }
    static const char SCSI[] = "DISC-SCSI-";
    if (strncmp(device, SCSI, sizeof SCSI - 1u) == 0)
    {
        const char *n = device + sizeof SCSI - 1u;
        if (*n < '1' || *n > '9')
        {
            return 0;
        }
        for (const char *p = n; *p; p++)
        {
            if (*p < '0' || *p > '9' || p - n > 3)
            {
                return 0;
            }
        }
        return 2;
    }
    return 0;
}

/* "<SINTRAN disc type>-<n>": a disc type of norskdata-ndfs's table of SINTRAN's disc names
 * (ndfs_disk_type_get, DISC-75MB and the rest) with a drive number. */
static bool sintran_disc_name(const char *device)
{
    const size_t count = ndfs_disk_type_count();
    for (size_t i = 0; i < count; i++)
    {
        const ndfs_disk_type_t *t = ndfs_disk_type_get(i);
        const size_t n = (t != NULL && t->name != NULL) ? strlen(t->name) : 0u;
        if (n == 0u || strncmp(device, t->name, n) != 0 || device[n] != '-' || device[n + 1] == '\0')
        {
            continue;
        }
        bool digits = true;
        for (const char *p = device + n + 1; *p && digits; p++)
        {
            digits = *p >= '0' && *p <= '9';
        }
        if (digits)
        {
            return true;
        }
    }
    return false;
}

static Mount *find_mount(const char *device, int unit)
{
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        if (s_mounts[i].used && s_mounts[i].unit == unit && strcmp(s_mounts[i].device, device) == 0)
        {
            return &s_mounts[i];
        }
    }
    return NULL;
}

int sx_disc_mount(const char *device, int unit, const char *image, char *why, size_t why_max)
{
    if (device == NULL || image == NULL || image[0] == '\0')
    {
        say(why, why_max, "%s", "a mount needs a drive and an image");
        return -1;
    }
    const int kind = drive_kind(device);
    if (kind == 0)
    {
        say(why, why_max, "no drive named %s (FLOPPY-DISC-1, DISC-SCSI-<n>)", device);
        return -1;
    }
    if (unit < 0 || (kind == 1 && unit >= SX_DISC_FLOPPY_UNITS))
    {
        say(why, why_max, "%s has units 0 and 1", device);
        return -1;
    }
    if (find_mount(device, unit) != NULL)
    {
        say(why, why_max, "the unit of %s holds an image: take it out first", device);
        return -1;
    }
    Mount *m = NULL;
    for (int i = 0; i < SX_DISC_MOUNTS_MAX && m == NULL; i++)
    {
        if (!s_mounts[i].used)
        {
            m = &s_mounts[i];
        }
    }
    if (m == NULL)
    {
        say(why, why_max, "%s", "every mount place is in use");
        return -1;
    }
    if (strlen(image) >= sizeof m->image || strlen(device) >= sizeof m->device)
    {
        say(why, why_max, "the image path %s is too long", image);
        return -1;
    }
    ndfs_filesystem_t *fs = NULL;
    if (ndfs_open_file(image, false, &fs) != NDFS_OK)
    {
        say(why, why_max, "%s is not an NDFS image that can be read and written", image);
        return -1;
    }
    memset(m, 0, sizeof *m);
    if (ndfs_get_directory_name(fs, m->name, sizeof m->name) != NDFS_OK)
    {
        ndfs_close(fs);
        say(why, why_max, "%s: the directory name on the disc is not read", image);
        return -1;
    }
    m->used = true;
    m->fs = fs;
    m->unit = unit;
    (void)snprintf(m->device, sizeof m->device, "%s", device);
    (void)snprintf(m->image, sizeof m->image, "%s", image);
    return 0;
}

static bool files_open_on(int slot)
{
    for (int i = 0; i < FILES_MAX; i++)
    {
        if (s_files[i].used && s_files[i].slot == slot)
        {
            return true;
        }
    }
    return false;
}

int sx_disc_unmount(const char *device, int unit, char *why, size_t why_max)
{
    Mount *m = (device != NULL) ? find_mount(device, unit) : NULL;
    if (m == NULL)
    {
        say(why, why_max, "no image in that unit of %s", device != NULL ? device : "");
        return -1;
    }
    if (m->entered)
    {
        say(why, why_max, "the directory %s is entered: RELEASE-DIRECTORY first", m->name);
        return -1;
    }
    if (files_open_on((int)(m - s_mounts)))
    {
        say(why, why_max, "a file on %s is open", m->name);
        return -1;
    }
    ndfs_close(m->fs);
    memset(m, 0, sizeof *m);
    return 0;
}

const char *sx_disc_image(const char *device, int unit)
{
    const Mount *m = (device != NULL) ? find_mount(device, unit) : NULL;
    return m != NULL ? m->image : NULL;
}

void sx_discs_reset(void)
{
    for (int i = 0; i < FILES_MAX; i++)
    {
        if (s_files[i].used)
        {
            ndfs_file_close(s_files[i].f);
        }
    }
    memset(s_files, 0, sizeof s_files);
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        if (s_mounts[i].used)
        {
            ndfs_close(s_mounts[i].fs);
        }
    }
    memset(s_mounts, 0, sizeof s_mounts);
    s_order = 0u;
}

/* ---- paths ---- */

/* A path ndmonlib gave, taken apart. kind: 0 not a disc path (the built-in's), 1 the disc's own
 * folder, 2 a user's folder, 3 a file, -1 a disc path that names no entered disc or has a form no
 * file has. ndfs_path: "USER/NAME:TYPE" (kind 3) or "USER" (kind 2). */
typedef struct
{
    int kind;
    Mount *m;
    int slot;
    char user[NDFS_NAME_MAX + 1];
    char ndfs_path[NDFS_NAME_MAX * 3 + 4];
    char object[NDFS_NAME_MAX * 2 + 2]; /* "NAME:TYPE" */
} DiscPath;

static bool is_sep(char c)
{
    return c == '/' || c == '\\';
}

static void parse(const char *path, DiscPath *out)
{
    memset(out, 0, sizeof *out);
    if (strncmp(path, ROOT_PREFIX, sizeof ROOT_PREFIX - 1u) != 0)
    {
        return;
    }
    out->kind = -1;
    const char *p = path + sizeof ROOT_PREFIX - 1u;
    int slot = 0;
    if (*p < '0' || *p > '9')
    {
        return;
    }
    while (*p >= '0' && *p <= '9')
    {
        slot = slot * 10 + (*p++ - '0');
        if (slot >= SX_DISC_MOUNTS_MAX)
        {
            return;
        }
    }
    if (!s_mounts[slot].used || !s_mounts[slot].entered)
    {
        return;
    }
    out->m = &s_mounts[slot];
    out->slot = slot;
    if (*p == '\0')
    {
        out->kind = 1;
        return;
    }
    if (!is_sep(*p++))
    {
        return;
    }
    size_t n = 0;
    while (*p && !is_sep(*p))
    {
        if (n + 1u >= sizeof out->user)
        {
            return;
        }
        out->user[n++] = *p++;
    }
    out->user[n] = '\0';
    if (n == 0u)
    {
        return;
    }
    if (*p == '\0')
    {
        (void)snprintf(out->ndfs_path, sizeof out->ndfs_path, "%s", out->user);
        out->kind = 2;
        return;
    }
    p++;
    /* "NAME.TYPE": the type after the last dot (ndmonlib's mon_translate_path). A side file
     * "NAME.TYPE.xat" or a name with no type is no file on the disc. */
    const char *dot = strrchr(p, '.');
    if (dot == NULL || dot == p || dot[1] == '\0' || strchr(p, '/') != NULL || strchr(p, '\\') != NULL)
    {
        return;
    }
    const size_t name_len = (size_t)(dot - p);
    if (memchr(p, '.', name_len) != NULL || name_len > NDFS_NAME_MAX || strlen(dot + 1) > NDFS_NAME_MAX)
    {
        return;
    }
    (void)snprintf(out->object, sizeof out->object, "%.*s:%s", (int)name_len, p, dot + 1);
    (void)snprintf(out->ndfs_path, sizeof out->ndfs_path, "%s/%s", out->user, out->object);
    out->kind = 3;
}

static bool user_exists(ndfs_filesystem_t *fs, const char *user)
{
    ndfs_user_entry_t *users = NULL;
    size_t count = 0;
    bool found = false;
    if (ndfs_get_users(fs, &users, &count) != NDFS_OK)
    {
        return false;
    }
    for (size_t i = 0; i < count && !found; i++)
    {
        found = strcmp(users[i].user_name, user) == 0;
    }
    ndfs_free_users(users);
    return found;
}

/* ---- the entry's functions ---- */

static int d_stat(void *ctx, const char *path, MonHostStat *out)
{
    DiscPath d;
    parse(path, &d);
    if (d.kind == 0)
    {
        return builtin()->stat(builtin()->ctx, path, out);
    }
    (void)ctx;
    memset(out, 0, sizeof *out);
    if (d.kind == 1)
    {
        out->exists = out->is_dir = true;
    }
    else if (d.kind == 2)
    {
        out->exists = out->is_dir = user_exists(d.m->fs, d.user);
    }
    else if (d.kind == 3)
    {
        ndfs_file_entry_t e;
        if (ndfs_get_metadata(d.m->fs, d.ndfs_path, &e) == NDFS_OK)
        {
            out->exists = out->is_plain = true;
            out->size = e.size;
            /* The file's dates stay 0 (none): the entry carries host times, and turning the disc's ND
             * dates into them needs the reverse of ndmonlib's host-to-SINTRAN date rule, which is not
             * written (sintranx BUGS.md S109). */
        }
    }
    return 0;
}

static int d_list(void *ctx, const char *dir, MonHostListFn fn, void *user)
{
    DiscPath d;
    parse(dir, &d);
    if (d.kind == 0)
    {
        return builtin()->list(builtin()->ctx, dir, fn, user);
    }
    (void)ctx;
    if (d.kind != 1 && d.kind != 2)
    {
        return 1;
    }
    if (d.kind == 2 && !user_exists(d.m->fs, d.user))
    {
        return 1;
    }
    ndfs_file_entry_t *e = NULL;
    size_t n = 0;
    if (ndfs_list_directory(d.m->fs, d.kind == 1 ? "" : d.user, &e, &n) != NDFS_OK)
    {
        return -1;
    }
    char name[NDFS_NAME_MAX * 2 + 2];
    for (size_t i = 0; i < n; i++)
    {
        if (d.kind == 1)
        {
            (void)snprintf(name, sizeof name, "%s", e[i].name);
        }
        else
        {
            (void)snprintf(name, sizeof name, "%s.%s", e[i].name, e[i].type);
        }
        if (fn(user, name) != 0)
        {
            break;
        }
    }
    ndfs_free_entries(e);
    return 0;
}

static int d_make_dir(void *ctx, const char *path)
{
    DiscPath d;
    parse(path, &d);
    if (d.kind == 0)
    {
        return builtin()->make_dir(builtin()->ctx, path);
    }
    (void)ctx;
    /* The disc's folder and a user it has are there; a user is not made by a file call. */
    if (d.kind == 1 || (d.kind == 2 && user_exists(d.m->fs, d.user)))
    {
        return 0;
    }
    return -1;
}

static int d_remove_dir(void *ctx, const char *path)
{
    DiscPath d;
    parse(path, &d);
    if (d.kind == 0)
    {
        return builtin()->remove_dir(builtin()->ctx, path);
    }
    (void)ctx;
    return -1; /* a user on a disc is not removed by a file call */
}

static int d_remove(void *ctx, const char *path)
{
    DiscPath d;
    parse(path, &d);
    if (d.kind == 0)
    {
        return builtin()->remove(builtin()->ctx, path);
    }
    (void)ctx;
    if (d.kind != 3)
    {
        return -1;
    }
    return ndfs_delete_file(d.m->fs, d.ndfs_path) == NDFS_OK ? 0 : -1;
}

static int d_rename(void *ctx, const char *from, const char *to)
{
    DiscPath a;
    DiscPath b;
    parse(from, &a);
    parse(to, &b);
    if (a.kind == 0 && b.kind == 0)
    {
        return builtin()->rename(builtin()->ctx, from, to);
    }
    (void)ctx;
    /* Within one disc only; a move between a disc and a folder or another disc is a copy, not a
     * rename. */
    if (a.kind != 3 || b.kind != 3 || a.m != b.m)
    {
        return -1;
    }
    bool there = false;
    if (ndfs_file_exists(b.m->fs, b.ndfs_path, &there) != NDFS_OK)
    {
        return -1;
    }
    if (there && ndfs_delete_file(b.m->fs, b.ndfs_path) != NDFS_OK)
    {
        return -1; /* the entry's contract: a file at `to` is replaced */
    }
    return ndfs_rename(a.m->fs, a.ndfs_path, b.ndfs_path) == NDFS_OK ? 0 : -1;
}

/* The entered list: entry 0 the main directory (the built-in's), then the entered discs in the order
 * they were entered. */
static int d_dir_count(void *ctx)
{
    (void)ctx;
    const int main = builtin()->dir_count(builtin()->ctx);
    if (main < 0)
    {
        return -1;
    }
    int n = main;
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        n += s_mounts[i].entered ? 1 : 0;
    }
    return n;
}

static void fill_info(const Mount *m, MonDirectoryInfo *out)
{
    memset(out, 0, sizeof *out);
    (void)snprintf(out->name, sizeof out->name, "%s", m->name);
    (void)snprintf(out->device, sizeof out->device, "%s", m->device);
    out->unit = m->unit;
    out->index = m->index;
    (void)snprintf(out->host_root, sizeof out->host_root, "%s%d", ROOT_PREFIX, (int)(m - s_mounts));
}

static int d_dir_entry(void *ctx, int i, MonDirectoryInfo *out)
{
    (void)ctx;
    const int main = builtin()->dir_count(builtin()->ctx);
    if (main < 0 || i < 0)
    {
        return -1;
    }
    if (i < main)
    {
        return builtin()->dir_entry(builtin()->ctx, i, out);
    }
    /* the (i - main)th entered disc, by the order entered */
    int want = i - main;
    unsigned last = 0u;
    for (;;)
    {
        const Mount *next = NULL;
        for (int k = 0; k < SX_DISC_MOUNTS_MAX; k++)
        {
            const Mount *m = &s_mounts[k];
            if (m->entered && m->order > last && (next == NULL || m->order < next->order))
            {
                next = m;
            }
        }
        if (next == NULL)
        {
            return -1;
        }
        if (want-- == 0)
        {
            fill_info(next, out);
            return 0;
        }
        last = next->order;
    }
}

static bool index_used(int index)
{
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        if (s_mounts[i].entered && s_mounts[i].index == index)
        {
            return true;
        }
    }
    return false;
}

static int d_enter_dir(void *ctx, const char *name, const char *device, int unit, MonDirectoryInfo *out)
{
    (void)ctx;
    const int kind = drive_kind(device);
    if (kind == 0 && sintran_disc_name(device))
    {
        /* A SINTRAN disc name sintranx has no drive for (DISC-75MB-1, the lane-2 pack's ENTER-DIRECTORY
         * PACK-ONE DISC-75MB-1 0): it may be the main directory's own drive, and what that is called is
         * the owner's decision, not made (ndmonlib BUGS M153). -1: ndmonlib stops the command by name. */
        return -1;
    }
    if (kind == 0)
    {
        return 030; /* NO SUCH DEVICE NAME (lane 2, FLE1: NO-SUCH-DEVICE) */
    }
    if (kind == 1 && (unit < 0 || unit >= SX_DISC_FLOPPY_UNITS))
    {
        return 033; /* NO SUCH LOGICAL UNIT (lane 2, FLE1: FLOPPY-DISC-1 unit 7) */
    }
    Mount *m = find_mount(device, unit);
    if (m == NULL)
    {
        /* An empty unit, and a hard disc unit with no image: what SINTRAN prints was not measured.
         * -1: ndmonlib stops the command by name. */
        return -1;
    }
    if (m->entered)
    {
        return 034; /* UNIT OCCUPIED (lane 2, initial-command-fails-lane2-2026-12-10.md) */
    }
    if (name[0] != '\0' && strcmp(name, m->name) != 0)
    {
        return 040; /* DIRECTORY NOT ON SPECIFIED UNIT (lane 2, FLE1: FLOPPY-1 for the floppy 210518C03-SW-01D) */
    }
    /* The directory index: the lowest one no entered disc has, from 1 (0 is the main directory's).
     * NOT MEASURED how SINTRAN picks it: lane 2 gave its first SCSI pack DIR INDEX 1 and the floppy
     * DIR INDEX 40 after earlier tries (sintranx BUGS.md S110). */
    int index = 1;
    while (index_used(index))
    {
        index++;
    }
    m->entered = true;
    m->index = index;
    m->order = ++s_order;
    fill_info(m, out);
    return 0;
}

static int d_release_dir(void *ctx, int index)
{
    (void)ctx;
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        Mount *m = &s_mounts[i];
        if (m->entered && m->index == index)
        {
            if (files_open_on(i))
            {
                return -1;
            }
            m->entered = false;
            m->index = 0;
            m->order = 0u;
            return 0;
        }
    }
    return -1;
}

/* ---- the bytes of a file ---- */

static DiscFile *mine(MonHostFile *f)
{
    const DiscFile *p = (const DiscFile *)(const void *)f;
    if (p >= s_files && p < s_files + FILES_MAX)
    {
        return (DiscFile *)(void *)f;
    }
    return NULL;
}

static int d_open(void *ctx, const char *path, const char *mode, MonHostFile **out)
{
    DiscPath d;
    parse(path, &d);
    if (d.kind == 0)
    {
        return builtin()->open(builtin()->ctx, path, mode, out);
    }
    (void)ctx;
    *out = NULL;
    if (d.kind != 3)
    {
        return -1;
    }
    DiscFile *slot = NULL;
    for (int i = 0; i < FILES_MAX && slot == NULL; i++)
    {
        if (!s_files[i].used)
        {
            slot = &s_files[i];
        }
    }
    if (slot == NULL)
    {
        return -1;
    }
    const bool make = mode[0] == 'w' || mode[0] == 'a'; /* "wb", "w+b", "ab": made when not there */
    const bool empty = mode[0] == 'w';                  /* "wb", "w+b": emptied */
    bool there = false;
    if (ndfs_file_exists(d.m->fs, d.ndfs_path, &there) != NDFS_OK)
    {
        return -1;
    }
    if (!there)
    {
        if (!make)
        {
            return -1;
        }
        static const uint8_t NOTHING[1] = {0};
        if (ndfs_write_file(d.m->fs, d.ndfs_path, NOTHING, 0u) != NDFS_OK)
        {
            return -1;
        }
    }
    ndfs_file_t *f = NULL;
    if (ndfs_file_open(d.m->fs, d.ndfs_path, &f) != NDFS_OK)
    {
        return -1;
    }
    if (empty && there && ndfs_file_set_size(f, 0u) != NDFS_OK)
    {
        ndfs_file_close(f);
        return -1;
    }
    slot->used = true;
    slot->slot = d.slot;
    slot->f = f;
    *out = (MonHostFile *)(void *)slot;
    return 0;
}

static long d_pread(void *ctx, MonHostFile *f, uint64_t pos, void *buf, size_t n)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->pread(builtin()->ctx, f, pos, buf, n);
    }
    (void)ctx;
    size_t got = 0;
    return ndfs_file_pread(df->f, pos, buf, n, &got) == NDFS_OK ? (long)got : -1;
}

static long d_pwrite(void *ctx, MonHostFile *f, uint64_t pos, const void *buf, size_t n)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->pwrite(builtin()->ctx, f, pos, buf, n);
    }
    (void)ctx;
    return ndfs_file_pwrite(df->f, pos, buf, n) == NDFS_OK ? (long)n : -1;
}

static int d_size(void *ctx, MonHostFile *f, uint64_t *out)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->size(builtin()->ctx, f, out);
    }
    (void)ctx;
    *out = ndfs_file_size(df->f);
    return 0;
}

static int d_truncate(void *ctx, MonHostFile *f, uint64_t size)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->truncate(builtin()->ctx, f, size);
    }
    (void)ctx;
    if (size > UINT32_MAX)
    {
        return -1;
    }
    return ndfs_file_set_size(df->f, (uint32_t)size) == NDFS_OK ? 0 : -1;
}

static int d_flush(void *ctx, MonHostFile *f)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->flush(builtin()->ctx, f);
    }
    (void)ctx;
    /* ndfs_file_pwrite has handed the pages, the free map and the master block to the image's backend
     * when it returns (norskdata-ndfs commit_writes); nothing is held back here. The backend's own
     * stdio buffer reaches the image file at the latest when the image is taken out (ndfs_close). */
    return 0;
}

static int d_close(void *ctx, MonHostFile *f)
{
    DiscFile *df = mine(f);
    if (df == NULL)
    {
        return builtin()->close(builtin()->ctx, f);
    }
    (void)ctx;
    ndfs_file_close(df->f);
    memset(df, 0, sizeof *df);
    return 0;
}

static const MonDirectoryHost s_host = {
    NULL,          d_stat,     d_list,       d_make_dir,  d_remove_dir, d_remove,  d_rename,
    d_dir_count,   d_dir_entry, d_open,      d_pread,     d_pwrite,     d_size,    d_truncate,
    d_flush,       d_close,    d_enter_dir,  d_release_dir,
};

const MonDirectoryHost *sx_discs_host(void)
{
    return &s_host;
}

int sx_discs_text(char *out, size_t outn)
{
    if (out == NULL || outn == 0u)
    {
        return -1;
    }
    size_t at = 0;
    out[0] = '\0';
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        const Mount *m = &s_mounts[i];
        if (!m->used)
        {
            continue;
        }
        char entered[48] = "";
        if (m->entered)
        {
            (void)snprintf(entered, sizeof entered, " : ENTERED, DIR INDEX %d", m->index);
        }
        const int w = snprintf(out + at, outn - at, "%s%s UNIT %d : %s : %s%s", at > 0u ? "\n" : "", m->device,
                               m->unit, m->image, m->name, entered);
        if (w < 0 || (size_t)w >= outn - at)
        {
            return -1;
        }
        at += (size_t)w;
    }
    if (at == 0u)
    {
        return snprintf(out, outn, "no disc images mounted") < (int)outn ? 0 : -1;
    }
    return 0;
}
