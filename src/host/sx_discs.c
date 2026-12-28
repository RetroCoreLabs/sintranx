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
#include "cJSON.h"
#include "mon_clock.h"
#include "mon_file_table.h" /* mon_nd_date_of, mon_nd_date_unpack */
#include "mon_log.h"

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
    ndfs_file_t *f; /* NULL for a side file */
    /* A side file (kinds 4 and 5 of parse()): its text in memory. Read: made from the object entry at the
     * open. Written: kept here and put into the object entry at the close (kind 4) or at the rename of
     * the write copy over the side file (kind 5). */
    int kind;
    bool writing;
    char *buf;
    size_t len;
    size_t cap;
    char path[300]; /* the path ndmonlib opened, parsed again at the close */
} DiscFile;

#define FILES_MAX 128

/* A side file's write copy closed and not yet renamed over the side file (mon_xat.c save_json writes
 * NAME.TYPE.xat.tmp whole, closes it, then renames it). */
typedef struct
{
    bool used;
    int slot;
    char ndfs_path[NDFS_NAME_MAX * 3 + 4];
    char *text;
    size_t len;
} Pending;

#define PENDING_MAX 8
static Pending s_pending[PENDING_MAX];

static void pending_drop(Pending *p)
{
    free(p->text);
    memset(p, 0, sizeof *p);
}

static Mount s_mounts[SX_DISC_MOUNTS_MAX];

/* The drive unit and directory name the root folder is (sx_discs_set_main_pack). */
static char s_main_device[32] = SX_DISC_MAIN_DEVICE;
static int s_main_unit = SX_DISC_MAIN_UNIT;
static char s_main_name[NDFS_NAME_MAX + 1] = SX_DISC_MAIN_NAME;
/* The main pack entered by an ENTER-DIRECTORY since the start: at boot SINTRAN enters it with the pack's
 * first initial command, which printed nothing on lane 2; sintranx has the root folder as the main directory
 * from the start, so that first command finds it already there. */
static bool s_main_entered;
/* The main pack's size in pages (sx_discs_set_main_size); 0: none given. */
static uint32_t s_main_size;
static DiscFile s_files[FILES_MAX];
static unsigned s_order;

/* The DIR INDEX numbers given so far, one per device and unit (BUGS S110; lane 2, ND-500 lane 2026-12-24,
 * ~/n500-lane/dirix2/transcript.txt, two floppy units and two SCSI IDs): a device and unit gets its number
 * at its first ENTER-DIRECTORY, even when that ENTER fails, keeps it after, and RELEASE-DIRECTORY does not
 * give it back. Floppies count from 40, other discs (SCSI measured) from 1; 0 is the main pack. A new
 * sintranx start counts again (lane 2: a fresh boot gave the first floppy 40); a restart inside one run is
 * not measured. */
typedef struct
{
    char device[32];
    int unit;
    int index;
} GivenIndex;

#define GIVEN_MAX          64
#define FIRST_FLOPPY_INDEX 40
#define FIRST_OTHER_INDEX  1
static GivenIndex s_given[GIVEN_MAX];
static int s_given_n;
static int s_next_floppy = FIRST_FLOPPY_INDEX;
static int s_next_other = FIRST_OTHER_INDEX;

/* The name index 243B gives in A (ndmonlib MonDirectoryInfo.name_index): one number per device name, not per
 * unit. Lane 2 (ND-500 lane, 2026-12-24, probes MONFK and MONFK2, runs r1, ra and rb): the main pack's device 0,
 * other device names 1, 2 ... in the order they were first used by an ENTER-DIRECTORY since the start, a refused
 * one too; all units of one name share it; a cold start counts again. The carve (L07 segment 6 S3FS, COLDE
 * 132072B calls GNNAM 133205B for a new device name, the first free entry of the table at 127510B) fits; read
 * in the listing, not stepped live. */
typedef struct
{
    char device[32];
    int index;
} GivenName;

#define NAMES_MAX 16
static GivenName s_names[NAMES_MAX];
static int s_names_n;
static int given_name(const char *device);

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
    for (int i = 0; i < PENDING_MAX; i++)
    {
        if (s_pending[i].used && s_pending[i].slot == (int)(m - s_mounts))
        {
            pending_drop(&s_pending[i]); /* a write copy never renamed: it goes with its disc */
        }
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
        if (s_files[i].used && s_files[i].f != NULL)
        {
            ndfs_file_close(s_files[i].f);
        }
        free(s_files[i].buf);
    }
    memset(s_files, 0, sizeof s_files);
    for (int i = 0; i < PENDING_MAX; i++)
    {
        pending_drop(&s_pending[i]);
    }
    for (int i = 0; i < SX_DISC_MOUNTS_MAX; i++)
    {
        if (s_mounts[i].used)
        {
            ndfs_close(s_mounts[i].fs);
        }
    }
    memset(s_mounts, 0, sizeof s_mounts);
    s_order = 0u;
    memset(s_given, 0, sizeof s_given);
    s_given_n = 0;
    s_next_floppy = FIRST_FLOPPY_INDEX;
    s_next_other = FIRST_OTHER_INDEX;
    memset(s_names, 0, sizeof s_names);
    s_names_n = 0;
    (void)snprintf(s_main_device, sizeof s_main_device, "%s", SX_DISC_MAIN_DEVICE);
    s_main_unit = SX_DISC_MAIN_UNIT;
    (void)snprintf(s_main_name, sizeof s_main_name, "%s", SX_DISC_MAIN_NAME);
    s_main_entered = false;
    s_main_size = 0u;
}

int sx_discs_set_main_pack(const char *device, int unit, const char *name, char *why, size_t why_max)
{
    if (device == NULL || drive_kind(device) != 0 || !sintran_disc_name(device) || strlen(device) >= sizeof s_main_device)
    {
        say(why, why_max, "the main pack's device %s is not a SINTRAN disc name with a number (e.g. DISC-75MB-1)",
            device != NULL ? device : "");
        return -1;
    }
    if (unit < 0 || unit > 7)
    {
        say(why, why_max, "the main pack's unit %d is not 0 to 7", unit);
        return -1;
    }
    const size_t n = (name != NULL) ? strlen(name) : 0u;
    if (n == 0u || n > NDFS_NAME_MAX || strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != n)
    {
        say(why, why_max, "the main pack's name %s is not 1 to %d of A-Z, 0-9 and '-'", name != NULL ? name : "",
            NDFS_NAME_MAX);
        return -1;
    }
    (void)snprintf(s_main_device, sizeof s_main_device, "%s", device);
    s_main_unit = unit;
    (void)snprintf(s_main_name, sizeof s_main_name, "%s", name);
    return 0;
}

/* ---- paths ---- */

/* A path ndmonlib gave, taken apart. kind: 0 not a disc path (the built-in's), 1 the disc's own
 * folder, 2 a user's folder, 3 a file, 4 a file's side file, 5 the side file's write copy, -1 a disc
 * path that names no entered disc or has a form no file has. ndfs_path: "USER/NAME:TYPE" (kinds 3, 4
 * and 5: the file itself) or "USER" (kind 2). */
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
    if (strchr(p, '/') != NULL || strchr(p, '\\') != NULL)
    {
        return;
    }
    /* "NAME.TYPE": the type after the last dot (ndmonlib's mon_translate_path). "NAME.TYPE.xat" is the
     * side file of NAME:TYPE (kind 4), "NAME.TYPE.xat.tmp" the copy ndmonlib writes before it renames it
     * over the side file (kind 5, mon_xat.c save_json). A name with no type is no file on the disc. */
    char base[NDFS_NAME_MAX * 2 + 2];
    size_t len = strlen(p);
    int kind = 3;
    if (len > 8u && strcmp(p + len - 8u, ".xat.tmp") == 0)
    {
        kind = 5;
        len -= 8u;
    }
    else if (len > 4u && strcmp(p + len - 4u, ".xat") == 0)
    {
        kind = 4;
        len -= 4u;
    }
    if (len >= sizeof base)
    {
        return;
    }
    memcpy(base, p, len);
    base[len] = '\0';
    const char *dot = strrchr(base, '.');
    if (dot == NULL || dot == base || dot[1] == '\0')
    {
        return;
    }
    const size_t name_len = (size_t)(dot - base);
    if (memchr(base, '.', name_len) != NULL || name_len > NDFS_NAME_MAX || strlen(dot + 1) > NDFS_NAME_MAX)
    {
        return;
    }
    (void)snprintf(out->object, sizeof out->object, "%.*s:%s", (int)name_len, base, dot + 1);
    (void)snprintf(out->ndfs_path, sizeof out->ndfs_path, "%s/%s", out->user, out->object);
    out->kind = kind;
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

/* ---- side files ---- */

/* A file on a disc keeps no side file: the keys ndmonlib keeps in NAME.TYPE.xat for a host file are
 * words of the file's object entry on the disc. Read, the side file is made from the entry; written, the
 * keys the entry has a word for go into it, and every other key is refused by name in the log (the
 * owner's decision 2026-12-19, passed on by the coordinator: "a key with no place on the disc is refused
 * by name"). The keys and their words:
 *   ndfs.access_bits, rights  the access word (offset 26); "rights" is RetroIO's name for the same word,
 *                             read first by mon_file_rights.c, so both are given and either may change it
 *   ndfs.file_type_flags      offset 28
 *   ndfs.total_open_count     offset 38
 *   ndfs.date_created, ndfs.last_read_date, ndfs.last_write_date   offsets 40, 44, 48 (packed ND dates)
 *   ndfs.host_created, ndfs.host_written   the created and last-write dates again, as host times: a disc
 *                             keeps no host times, so they are the SINTRAN dates turned by ndmonlib's one date
 *                             rule (mon_clock.h: 30 years back, fixed), both ways - the owner's decision
 *                             2026-12-19 (sintranx BUGS S111). A date of 0 (none) is host time 0. The file's own
 *                             host time (d_stat) is its last-write date the same way, so a file is never taken as
 *                             edited on the host. When a write changes both forms of one date, the SINTRAN date
 *                             is kept.
 *   rights.owner              ndmonlib's creator (mon_rights_new_file). SINTRAN keeps none: lane 2, user A
 *                             making (B)AFILE:DATA as B's friend, put the entry in B's object block, filed
 *                             under B, with nothing of A in it (nd-lang docs/measurements/
 *                             file-in-another-users-area-lane2-2026-12-19.md). So a written creator, any
 *                             user, is taken and kept nowhere, and none is served.
 * Read only (served from the entry; written back unchanged they are taken, changed they are refused by name),
 * for ndmonlib's FILE-STATISTICS on a disc file, the names agreed with the second MON lane 2026-12-21:
 *   ndfs.file_number          the FILE number SINTRAN prints (norskdata-ndfs file_number, its measured
 *                             placement rule), not the raw slot: the two are equal only in a user's first
 *                             object block
 *   ndfs.disc_pages_in_file   the pages the file holds on the disc (pages_in_file)
 *   ndfs.next_version, ndfs.prev_version   the version links, offsets 22 and 24, as raw words. Measured on
 *                             lane 2 (lane B, nd-lang ue-installer-commands-lane2-2026-12-21.md section 5.16):
 *                             next points to the next higher version, prev to the next lower one, each end
 *                             to itself; a single-version file has both pointing to itself. No version number
 *                             is stored. Whether the words hold the slot or the FILE number past the first
 *                             object block is not measured.
 *   ndfs.object_slot          the entry's own raw slot (object_index, page * 32 + slot), so a link can be
 *                             compared with it
 * No place, refused when set: ndfs.parity (ndmonlib's "only 7-bit bytes" flag; absent means not
 * flagged), ndfs.pages_in_file (ndmonlib's reserved pages of a contiguous file, counted against the
 * user's page quota in USERS.JSON, which a disc user is not in), and any other key. */

typedef struct
{
    const char *key;
    uint32_t field; /* NDFS_OBJ_* */
    uint32_t max;   /* for a word */
    bool host;      /* the date of field as a host time */
    bool ro;        /* read only: served from the entry, a changed value refused */
} XatKey;

/* The read-only words: not NDFS_OBJ_* fields (ndfs_update_object has no field for them), so never written. */
#define XAT_FILE_NUMBER  0x01000000u
#define XAT_DISC_PAGES   0x02000000u
#define XAT_NEXT_VERSION 0x04000000u
#define XAT_PREV_VERSION 0x08000000u
#define XAT_OBJECT_SLOT  0x10000000u

static const XatKey XAT_KEYS[] = {
    {"ndfs.access_bits", NDFS_OBJ_ACCESS, 0x7FFFu, false, false},
    {"rights", NDFS_OBJ_ACCESS, 0x7FFFu, false, false},
    {"ndfs.file_type_flags", NDFS_OBJ_FILE_TYPE_FLAGS, 0xFFFFu, false, false},
    {"ndfs.total_open_count", NDFS_OBJ_TOTAL_OPEN_COUNT, 0xFFFFu, false, false},
    {"ndfs.date_created", NDFS_OBJ_DATE_CREATED, 0xFFFFFFFFu, false, false},
    {"ndfs.last_read_date", NDFS_OBJ_LAST_READ, 0xFFFFFFFFu, false, false},
    {"ndfs.last_write_date", NDFS_OBJ_LAST_WRITE, 0xFFFFFFFFu, false, false},
    {"ndfs.host_created", NDFS_OBJ_DATE_CREATED, 0u, true, false},
    {"ndfs.host_written", NDFS_OBJ_LAST_WRITE, 0u, true, false},
    {"ndfs.file_number", XAT_FILE_NUMBER, 0xFFFFFFFFu, false, true},
    {"ndfs.disc_pages_in_file", XAT_DISC_PAGES, 0xFFFFFFFFu, false, true},
    {"ndfs.next_version", XAT_NEXT_VERSION, 0xFFFFu, false, true},
    {"ndfs.prev_version", XAT_PREV_VERSION, 0xFFFFu, false, true},
    {"ndfs.object_slot", XAT_OBJECT_SLOT, 0xFFFFFFFFu, false, true},
};
#define XAT_KEY_COUNT (sizeof XAT_KEYS / sizeof XAT_KEYS[0])

static uint32_t entry_word(const ndfs_object_entry_t *e, uint32_t field)
{
    switch (field)
    {
    case NDFS_OBJ_ACCESS:
        return e->access_bits;
    case NDFS_OBJ_FILE_TYPE_FLAGS:
        return e->file_type_flags;
    case NDFS_OBJ_TOTAL_OPEN_COUNT:
        return e->total_open_count;
    case NDFS_OBJ_DATE_CREATED:
        return e->date_created;
    case NDFS_OBJ_LAST_READ:
        return e->last_read_date;
    case XAT_FILE_NUMBER:
        return e->file_number;
    case XAT_DISC_PAGES:
        return e->pages_in_file;
    case XAT_NEXT_VERSION:
        return e->next_version;
    case XAT_PREV_VERSION:
        return e->prev_version;
    case XAT_OBJECT_SLOT:
        return e->object_index;
    default:
        return e->last_write_date;
    }
}

/* A packed SINTRAN date as a host time by ndmonlib's rule (mon_date_sintran_to_host). 0 for the date 0;
 * -1 when the word is no date (a month or day out of range). */
static int64_t host_of_date(uint32_t word)
{
    if (word == 0u)
    {
        return 0;
    }
    MonNdDate d;
    mon_nd_date_unpack(word, &d);
    struct tm s;
    memset(&s, 0, sizeof s);
    s.tm_year = d.year - 1900;
    s.tm_mon = d.month - 1;
    s.tm_mday = d.day;
    s.tm_hour = d.hour;
    s.tm_min = d.minute;
    s.tm_sec = d.second;
    time_t t = 0;
    if (d.hour > 23 || d.minute > 59 || d.second > 59 || mon_date_sintran_to_host(&s, &t) != 0 || t <= 0)
    {
        return -1;
    }
    return (int64_t)t;
}

/* A host time as a packed SINTRAN date by the same rule (mon_nd_date_of); 0 for host time 0. */
static uint32_t date_of_host(int64_t t)
{
    return t == 0 ? 0u : mon_nd_date_of((time_t)t);
}

static void set_word(ndfs_object_update_t *u, uint32_t field, uint32_t v)
{
    u->fields |= field;
    switch (field)
    {
    case NDFS_OBJ_ACCESS:
        u->access_bits = (uint16_t)v;
        break;
    case NDFS_OBJ_FILE_TYPE_FLAGS:
        u->file_type_flags = (uint16_t)v;
        break;
    case NDFS_OBJ_TOTAL_OPEN_COUNT:
        u->total_open_count = (uint16_t)v;
        break;
    case NDFS_OBJ_DATE_CREATED:
        u->date_created = v;
        break;
    case NDFS_OBJ_LAST_READ:
        u->last_read_date = v;
        break;
    default:
        u->last_write_date = v;
        break;
    }
}

/* The object entry of a parsed file path (kinds 3, 4, 5). 0, or -1 when the file is not on the disc. */
static int entry_of(const DiscPath *d, ndfs_object_entry_t *e)
{
    return ndfs_get_object_entry(d->m->fs, d->object, d->user, e) == NDFS_OK ? 0 : -1;
}

/* The side file's text, made from the entry; malloc'd, *len its length. NULL when the file is not there. */
static char *xat_text(const DiscPath *d, size_t *len)
{
    ndfs_object_entry_t e;
    if (entry_of(d, &e) != 0)
    {
        return NULL;
    }
    char *t = malloc(1024u);
    if (t == NULL)
    {
        return NULL;
    }
    size_t n = 0;
    n += (size_t)snprintf(t + n, 1024u - n, "{");
    for (size_t i = 0; i < XAT_KEY_COUNT; i++)
    {
        const XatKey *k = &XAT_KEYS[i];
        const uint32_t w = entry_word(&e, k->field);
        const int64_t h = k->host ? host_of_date(w) : 0;
        if (k->host && h < 0)
        {
            /* A date word that is no date: given as text, so ndmonlib stops by name ("is not a whole number")
             * instead of reading a made-up time. */
            n += (size_t)snprintf(t + n, 1024u - n, "%s\n\t\"%s\":\t\"no date: %lu\"", i == 0u ? "" : ",", k->key,
                                  (unsigned long)w);
        }
        else
        {
            n += (size_t)snprintf(t + n, 1024u - n, "%s\n\t\"%s\":\t%lld", i == 0u ? "" : ",", k->key,
                                  k->host ? (long long)h : (long long)w);
        }
    }
    n += (size_t)snprintf(t + n, 1024u - n, "\n}\n"); /* no rights.owner: the disc keeps no creator */
    *len = n;
    return t;
}

/* The side file's new text put into the object entry. 0 done, -1 refused (the reason in the log). */
static int xat_apply(const DiscPath *d, const char *text, size_t len)
{
    ndfs_object_entry_t e;
    if (entry_of(d, &e) != 0)
    {
        mon_log(MON_LOG_WARN, "disc %s: the side file of %s written, but the file is not on the disc", d->m->name,
                d->ndfs_path);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength(text, len);
    if (!cJSON_IsObject(root))
    {
        cJSON_Delete(root);
        mon_log(MON_LOG_WARN, "disc %s: the side file written for %s is not a JSON object", d->m->name, d->ndfs_path);
        return -1;
    }
    ndfs_object_update_t u;
    memset(&u, 0, sizeof u);
    int rc = 0;
    /* Two rounds: the SINTRAN words first, then the host times, which change a date only when its SINTRAN key
     * did not. */
    uint32_t set_by_word = 0u;
    for (int round = 0; round < 2 && rc == 0; round++)
    {
        for (const cJSON *it = root->child; it != NULL && rc == 0; it = it->next)
        {
            const XatKey *k = NULL;
            for (size_t i = 0; i < XAT_KEY_COUNT && k == NULL; i++)
            {
                k = strcmp(it->string, XAT_KEYS[i].key) == 0 ? &XAT_KEYS[i] : NULL;
            }
            if (k == NULL)
            {
                if (round == 1 || (strcmp(it->string, "ndfs.parity") == 0 && cJSON_IsFalse(it)))
                {
                    continue; /* parity not flagged: what the disc holds; an unknown key is named in round 0 */
                }
                if (strcmp(it->string, "rights.owner") == 0 && cJSON_IsString(it))
                {
                    continue; /* the creator: SINTRAN keeps none in the entry (lane 2, see the key list) */
                }
                mon_log(MON_LOG_WARN, "disc %s: %s: the side file key %s has no place in the file's object entry "
                        "on the disc: refused", d->m->name, d->ndfs_path, it->string);
                rc = -1;
                break;
            }
            if (k->host != (round == 1))
            {
                continue;
            }
            const double v = cJSON_IsNumber(it) ? it->valuedouble : -1.0;
            const double max = k->host ? 9007199254740991.0 : (double)k->max;
            if (v < 0.0 || v > max || v != (double)(int64_t)v)
            {
                mon_log(MON_LOG_WARN, "disc %s: %s: the side file key %s is not a whole number from 0 to %.0f: "
                        "refused", d->m->name, d->ndfs_path, it->string, max);
                rc = -1;
                break;
            }
            const uint32_t old = entry_word(&e, k->field);
            if (k->ro)
            {
                if ((uint32_t)v == old)
                {
                    continue; /* written back as served */
                }
                mon_log(
                    MON_LOG_WARN,
                    "disc %s: %s: the side file key %s is read only (the disc's own word, %lu): "
                    "refused",
                    d->m->name, d->ndfs_path, it->string, (unsigned long)old);
                rc = -1;
                break;
            }
            uint32_t w;
            if (k->host)
            {
                if ((set_by_word & k->field) != 0u || (int64_t)v == host_of_date(old))
                {
                    continue; /* the SINTRAN key of this date was written too, or no change */
                }
                w = date_of_host((int64_t)v);
            }
            else
            {
                w = (uint32_t)v;
                if (w == old)
                {
                    continue; /* no change */
                }
                set_by_word |= k->field;
            }
            if (k->field == NDFS_OBJ_ACCESS && (u.fields & NDFS_OBJ_ACCESS) && u.access_bits != w)
            {
                mon_log(MON_LOG_WARN, "disc %s: %s: the side file keys rights and ndfs.access_bits give two access "
                        "words: refused", d->m->name, d->ndfs_path);
                rc = -1;
                break;
            }
            set_word(&u, k->field, w);
        }
    }
    /* A key the side file had that the new text leaves out: the entry has the word, so it cannot go. */
    for (size_t i = 0; i < XAT_KEY_COUNT && rc == 0; i++)
    {
        if (cJSON_GetObjectItemCaseSensitive(root, XAT_KEYS[i].key) == NULL)
        {
            mon_log(MON_LOG_WARN, "disc %s: %s: the side file key %s taken out, but the object entry keeps the "
                    "word: refused", d->m->name, d->ndfs_path, XAT_KEYS[i].key);
            rc = -1;
        }
    }
    cJSON_Delete(root);
    if (rc == 0 && u.fields != 0u && ndfs_update_object(d->m->fs, d->ndfs_path, &u) != NDFS_OK)
    {
        mon_log(MON_LOG_WARN, "disc %s: %s: the object entry could not be written", d->m->name, d->ndfs_path);
        rc = -1;
    }
    return rc;
}

static Pending *pending_find(const DiscPath *d)
{
    for (int i = 0; i < PENDING_MAX; i++)
    {
        if (s_pending[i].used && s_pending[i].slot == d->slot && strcmp(s_pending[i].ndfs_path, d->ndfs_path) == 0)
        {
            return &s_pending[i];
        }
    }
    return NULL;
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
            /* Its host time: the last-write date by ndmonlib's date rule (see "side files" above); 0 when the
             * file has none or the word is no date (its side file then names that). */
            ndfs_object_entry_t oe;
            if (entry_of(&d, &oe) == 0)
            {
                const int64_t h = host_of_date(oe.last_write_date);
                out->mtime = h > 0 ? h : 0;
            }
        }
    }
    else if (d.kind == 4)
    {
        size_t len = 0;
        char *t = xat_text(&d, &len);
        if (t != NULL)
        {
            out->exists = out->is_plain = true;
            out->size = len;
            free(t);
        }
    }
    else if (d.kind == 5)
    {
        const Pending *p = pending_find(&d);
        if (p != NULL)
        {
            out->exists = out->is_plain = true;
            out->size = p->len;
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
    if (d.kind == 5)
    {
        Pending *p = pending_find(&d);
        if (p != NULL)
        {
            pending_drop(p);
        }
        return 0;
    }
    if (d.kind == 4)
    {
        /* The object entry goes with its file only (ndmonlib deletes the file first, and then finds no
         * side file, mon_file_table.c). */
        mon_log(MON_LOG_WARN, "disc %s: the side file of %s cannot be deleted: its keys are the file's object "
                "entry", d.m->name, d.ndfs_path);
        return -1;
    }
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
    /* A side file's write copy renamed over the side file: its keys go into the object entry. */
    if (a.kind == 5 && b.kind == 4 && a.m == b.m && strcmp(a.ndfs_path, b.ndfs_path) == 0)
    {
        Pending *p = pending_find(&a);
        if (p == NULL)
        {
            return -1;
        }
        const int rc = xat_apply(&b, p->text, p->len);
        pending_drop(p);
        return rc;
    }
    /* Within one disc only; a move between a disc and a folder or another disc is a copy, not a
     * rename. A side file is not renamed: its keys moved with the file's object entry. */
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

int sx_discs_set_main_size(uint32_t pages, char *why, size_t why_max)
{
    if (pages == 0u || pages > MON_DIRECTORY_MAX_PAGES)
    {
        say(why, why_max, "the main pack's size %lu is not 1 to %lu pages (2^30 - 1)",
            (unsigned long)pages, (unsigned long)MON_DIRECTORY_MAX_PAGES);
        return -1;
    }
    s_main_size = pages;
    return 0;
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

/* 244B GetDirEntry's words 5 to 20 for an entered floppy: the directory's record, bytes 2016 to 2047 of the
 * floppy's first page (disk page 0), high byte first as the ND keeps a word (ndmonlib MonDirectoryInfo.dir_record).
 * Lane 2, APPGB boots 4, 308 and 584: the words 244B gave were byte-equal to those bytes of the floppy images
 * (Question 67, Ronny's answer, 2026-12-28). Only a floppy: for a hard disc (DISC-SCSI-n) the same words were
 * never measured, so none is given and 244B stops by name there. A page that cannot be read gives none too. */
#define DIR_RECORD_OFFSET 2016u
static void fill_dir_record(const Mount *m, MonDirectoryInfo *out)
{
    _Static_assert(DIR_RECORD_OFFSET + 2u * (sizeof out->dir_record / sizeof out->dir_record[0]) <= NDFS_PAGE_SIZE,
                   "the directory record lies inside the first page");
    if (drive_kind(m->device) != 1)
    {
        return;
    }
    uint8_t page[NDFS_PAGE_SIZE];
    if (ndfs_read_disk_page(m->fs, 0u, page) != NDFS_OK)
    {
        return;
    }
    for (size_t k = 0; k < sizeof out->dir_record / sizeof out->dir_record[0]; k++)
    {
        const uint8_t *w = page + DIR_RECORD_OFFSET + 2u * k;
        out->dir_record[k] = (uint16_t)(((unsigned)w[0] << 8) | w[1]);
    }
    out->has_dir_record = true;
}

static void fill_info(const Mount *m, MonDirectoryInfo *out)
{
    memset(out, 0, sizeof *out);
    (void)snprintf(out->name, sizeof out->name, "%s", m->name);
    (void)snprintf(out->device, sizeof out->device, "%s", m->device);
    out->unit = m->unit;
    out->index = m->index;
    out->has_name_index = true;
    out->name_index =
        given_name(m->device); /* given at its first ENTER, before the mount was entered */
    (void)snprintf(out->host_root, sizeof out->host_root, "%s%d", ROOT_PREFIX, (int)(m - s_mounts));
    /* DIRECTORY-STATISTICS of a directory on a disc image: the four numbers SINTRAN prints, read from the
     * image as SINTRAN reads them from the directory and its bit file (DIRST, L07 S3FS 141531B): the
     * directory's size (its capacity), the unreserved pages it keeps (directory field 23B), the 0 bits of
     * the bit file over pages 0 .. size-1 and their longest run (norskdata-ndfs counts them the DIRST way).
     * Lane 2 boot 129, floppy 210691D04-XX-01D: 1 unreserved, 304 unused of 616, largest area 200. An image
     * whose counts cannot be read gives none, and DIRECTORY-STATISTICS stops by name. */
    const ndfs_master_block_t *mb = NULL;
    uint32_t size = 0;
    uint32_t unused = 0;
    uint32_t largest = 0;
    if (ndfs_get_capacity_pages(m->fs, &size) == NDFS_OK &&
        ndfs_get_master_block(m->fs, &mb) == NDFS_OK && mb != NULL &&
        ndfs_get_free_pages(m->fs, &unused) == NDFS_OK &&
        ndfs_get_largest_free_run(m->fs, &largest) == NDFS_OK)
    {
        out->size_pages = size;
        out->has_disc_counts = true;
        out->pages_unreserved = mb->unreserved_pages;
        out->pages_unused = unused;
        out->largest_free_area = largest;
    }
    fill_dir_record(m, out);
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
        const int rc = builtin()->dir_entry(builtin()->ctx, i, out);
        if (rc == 0 && out->is_main)
        {
            /* The root folder is the main pack named by the root's setting (sx_discs_set_main_pack). */
            (void)snprintf(out->name, sizeof out->name, "%s", s_main_name);
            (void)snprintf(out->device, sizeof out->device, "%s", s_main_device);
            out->unit = s_main_unit;
            out->size_pages = s_main_size;
            out->has_name_index = true; /* the main pack's device: 0 (lane 2, MONFK) */
            out->name_index = 0;
        }
        return rc;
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

/* The name index of a device name (s_names): the one it was given, or the next from 1. -1 when the table
 * is full (not measured how many SINTRAN keeps; the caller stops by name). */
static int given_name(const char *device)
{
    for (int i = 0; i < s_names_n; i++)
    {
        if (strcmp(s_names[i].device, device) == 0)
        {
            return s_names[i].index;
        }
    }
    if (s_names_n >= NAMES_MAX)
    {
        return -1;
    }
    GivenName *g = &s_names[s_names_n++];
    (void)snprintf(g->device, sizeof g->device, "%s", device);
    g->index = s_names_n; /* 1, 2 ...; 0 is the main pack's device */
    return g->index;
}

/* The DIR INDEX of a device and unit (s_given): the one it was given, or the next of its kind's count.
 * kind 1 a floppy, else another disc. -1 when the table is full: not measured how many SINTRAN keeps, the
 * caller stops the command by name. Where SINTRAN starts the counts at 40 and 1 in its code: NOT VALIDATED
 * (the measurement is lane 2's answers, not the carve). */
static int given_index(const char *device, int unit, int kind)
{
    for (int i = 0; i < s_given_n; i++)
    {
        if (s_given[i].unit == unit && strcmp(s_given[i].device, device) == 0)
        {
            return s_given[i].index;
        }
    }
    if (s_given_n >= GIVEN_MAX)
    {
        return -1;
    }
    GivenIndex *g = &s_given[s_given_n++];
    (void)snprintf(g->device, sizeof g->device, "%s", device);
    g->unit = unit;
    g->index = (kind == 1) ? s_next_floppy++ : s_next_other++;
    return g->index;
}

static int d_enter_dir(void *ctx, const char *name, const char *device, int unit, MonDirectoryInfo *out)
{
    (void)ctx;
    if (strcmp(device, s_main_device) == 0 && unit == s_main_unit)
    {
        if (!s_main_entered)
        {
            /* The first ENTER-DIRECTORY of the main pack since the start: SINTRAN's boot enters the pack with
             * it and printed nothing (lane 2, initial-command-fails-lane2-2026-12-10.md boots 1 and 2: the
             * pack's initial command ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0). The root folder is that directory
             * already. Another name first: not measured, stopped by name. */
            if (strcmp(name, s_main_name) != 0)
            {
                return -1;
            }
            s_main_entered = true;
            memset(out, 0, sizeof *out);
            (void)snprintf(out->name, sizeof out->name, "%s", s_main_name);
            (void)snprintf(out->device, sizeof out->device, "%s", s_main_device);
            out->unit = s_main_unit;
            out->size_pages = s_main_size;
            out->has_name_index = true;
            out->name_index = 0;
            out->is_main = true;
            out->is_default = true;
            return 0;
        }
        /* After that: UNIT OCCUPIED for its own name, an empty name, a short name and another name alike
         * (lane 2, nd-lang docs/measurements/enter-main-pack-lane2-2026-12-19.md and
         * initial-command-fails-lane2-2026-12-10.md). */
        return 034;
    }
    const int kind = drive_kind(device);
    if (kind == 0 && sintran_disc_name(device))
    {
        /* A SINTRAN disc name sintranx has no drive for, or another unit of the main pack's drive: lane 2
         * answered TRANSFER ERROR and a disc error report for its empty unit 1 (enter-main-pack-lane2-2026-12-19.md);
         * what an empty unit of another drive gives was not measured. -1: ndmonlib stops the command by name. */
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
    /* The number is given here, before the unit is read: lane 2's SCSI unit 1 with no pack (TRANSFER ERROR)
     * took 1 and unit 0 then got 2 (BUGS S110). Which other refusals take one was not measured; they all
     * pass here. */
    const int index = given_index(device, unit, kind);
    if (index < 0 || given_name(device) < 0)
    {
        return -1;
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
    if (d.kind != 3 && d.kind != 4 && d.kind != 5)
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
    if (d.kind != 3)
    {
        /* A side file in memory: read whole ("rb") or written whole ("wb", "w+b"), as mon_xat.c does. */
        const bool write = mode[0] == 'w';
        if (!write && mode[0] != 'r')
        {
            return -1;
        }
        if (strlen(path) >= sizeof slot->path)
        {
            return -1;
        }
        char *buf = NULL;
        size_t len = 0;
        if (!write && d.kind == 4)
        {
            buf = xat_text(&d, &len);
        }
        else if (!write)
        {
            const Pending *p = pending_find(&d);
            buf = p != NULL ? malloc(p->len + 1u) : NULL;
            if (buf != NULL)
            {
                memcpy(buf, p->text, p->len);
                len = p->len;
            }
        }
        else
        {
            buf = malloc(256u);
        }
        if (buf == NULL)
        {
            return -1; /* a side file not there, or no memory */
        }
        memset(slot, 0, sizeof *slot);
        slot->used = true;
        slot->slot = d.slot;
        slot->kind = d.kind;
        slot->writing = write;
        slot->buf = buf;
        slot->len = len;
        slot->cap = write ? 256u : len;
        (void)snprintf(slot->path, sizeof slot->path, "%s", path);
        *out = (MonHostFile *)(void *)slot;
        return 0;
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
    memset(slot, 0, sizeof *slot);
    slot->used = true;
    slot->slot = d.slot;
    slot->f = f;
    slot->kind = 3;
    *out = (MonHostFile *)(void *)slot;
    return 0;
}

/* Room for `need` bytes in a side file being written. 0, or -1 with no memory. */
static int room(DiscFile *df, size_t need)
{
    if (need <= df->cap)
    {
        return 0;
    }
    size_t cap = df->cap * 2u;
    while (cap < need)
    {
        cap *= 2u;
    }
    char *b = realloc(df->buf, cap);
    if (b == NULL)
    {
        return -1;
    }
    df->buf = b;
    df->cap = cap;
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
    if (df->f == NULL)
    {
        /* a side file in memory */
        if (pos >= df->len)
        {
            return 0;
        }
        const size_t got = (df->len - (size_t)pos) < n ? (df->len - (size_t)pos) : n;
        memcpy(buf, df->buf + pos, got);
        return (long)got;
    }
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
    if (df->f == NULL)
    {
        if (!df->writing || pos > 65536u || room(df, (size_t)pos + n) != 0)
        {
            return -1; /* opened for read, or a side file far larger than any ndmonlib writes */
        }
        if (pos > df->len)
        {
            memset(df->buf + df->len, 0, (size_t)pos - df->len);
        }
        memcpy(df->buf + pos, buf, n);
        if ((size_t)pos + n > df->len)
        {
            df->len = (size_t)pos + n;
        }
        return (long)n;
    }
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
    *out = df->f != NULL ? ndfs_file_size(df->f) : df->len;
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
    if (df->f == NULL)
    {
        if (!df->writing || size > df->len)
        {
            return -1; /* ndmonlib only empties a side file it writes; growing one was never asked for */
        }
        df->len = (size_t)size;
        return 0;
    }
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
    int rc = 0;
    if (df->f != NULL)
    {
        ndfs_file_close(df->f);
    }
    else if (df->writing)
    {
        DiscPath d;
        parse(df->path, &d);
        if (d.kind == 4)
        {
            rc = xat_apply(&d, df->buf, df->len); /* the side file written in place */
        }
        else if (d.kind == 5)
        {
            /* the write copy: kept until it is renamed over the side file */
            Pending *p = pending_find(&d);
            for (int i = 0; i < PENDING_MAX && p == NULL; i++)
            {
                p = s_pending[i].used ? NULL : &s_pending[i];
            }
            if (p == NULL)
            {
                rc = -1;
            }
            else
            {
                free(p->text);
                p->used = true;
                p->slot = d.slot;
                (void)snprintf(p->ndfs_path, sizeof p->ndfs_path, "%s", d.ndfs_path);
                p->text = df->buf;
                p->len = df->len;
                df->buf = NULL;
            }
        }
        else
        {
            rc = -1; /* its disc was released while it was open */
        }
    }
    free(df->buf);
    memset(df, 0, sizeof *df);
    return rc;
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
