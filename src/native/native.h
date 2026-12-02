/*
 * native.h - the door a native sintranx program (one that runs on the host CPU, like the file
 * browser) has into the SINTRAN kernel.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decisions, 2026-12-02 (src/docs/plan-native-apps.md): a native program is a SINTRAN
 * program of its session; it reaches the kernel only through this layer; every call is checked
 * with SINTRAN's own file rights as the session's user, the same checks a MON call gets.
 *
 * How it keeps the kernel safe: every call is a job on the kernel thread's queue
 * (sx_session_kernel_call), the only thread that touches ndmonlib's records. The job serves the
 * caller's session, so ndmonlib checks rights as that user. Answers are copied into the
 * caller's own buffers, bounded by the sizes it gives; the caller never gets a pointer into the
 * kernel's records, so it cannot change them. Many native programs can call at once: their
 * jobs wait in the queue and run one at a time.
 *
 * Calls answer 0, or -1 with the reason in why (a NULL argument, a refusal by ndmonlib with
 * its text, or a case not measured on SINTRAN III, named).
 */
#ifndef NATIVE_H
#define NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "run.h"

#define SX_NATIVE_USER_MAX 32  /* a user name and its terminating zero */
#define SX_NATIVE_FILE_MAX 100 /* NAME:TYPE and its terminating zero */

/** One file as a listing gives it. */
typedef struct
{
    char name_type[SX_NATIVE_FILE_MAX]; /* NAME:TYPE in capitals */
    unsigned object_index;              /* its slot in the user's directory (listing order) */
} SxNativeFile;

/** A file's rights as SINTRAN III keeps them (mon_file_rights.h). */
typedef struct
{
    unsigned word;                 /* the access word: own, friend and public tiers */
    char owner[SX_NATIVE_USER_MAX];
    unsigned tier;                 /* the caller's letters: the tier that applies to its user */
} SxNativeRights;

/** One fact about a file (ndmonlib MonFileFact), with its reason copied. */
typedef enum
{
    SX_FACT_UNKNOWN = 0, /* the file layer does not hold it: why says the reason */
    SX_FACT_KNOWN = 1,   /* value */
    SX_FACT_NEVER = 2    /* a date SINTRAN III holds as 0 (never opened that way) */
} SxFactState;

typedef struct
{
    SxFactState state;
    uint32_t value;
    char why[120];
} SxNativeFact;

/** What SINTRAN III keeps about a file, as FILE-STATISTICS lists it (ndmonlib mon_file_info). */
typedef struct
{
    uint32_t object_index;
    uint32_t version;
    SxNativeFact bytes;
    SxNativeFact pages;
    SxNativeFact created;      /* a packed ND date word: sx_native_date_text */
    SxNativeFact last_read;
    SxNativeFact last_written;
    SxNativeFact times_opened;
} SxNativeInfo;

/** A native program's door: its session and the runner holding the kernel. */
typedef struct SxNative SxNative;

/**
 * @brief Open the door for a native program running in session s.
 * @param r The runner (owns the kernel thread).
 * @param s The program's session; its user is the user every call is checked as.
 * @return The door, or NULL (bad arguments, out of memory). Close it with sx_native_close.
 */
SxNative *sx_native_open(SxRunner *r, SxSession *s);

/** @brief Close a door from sx_native_open (NULL: nothing). */
void sx_native_close(SxNative *n);

/**
 * @brief The users of the SINTRAN root, in the order of its user list (USERS.JSON), as
 *        LIST-FILES (USER) looks at them.
 * @param n The door.
 * @param names Gets the names.
 * @param max Rows in names.
 * @param count Gets how many names there are (can be more than max; only max are written).
 * @param why Gets the reason on failure.
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_native_users(SxNative *n, char (*names)[SX_NATIVE_USER_MAX], size_t max, size_t *count,
                    char *why, size_t whyn);

/**
 * @brief The files of a user that the caller may see, in directory order. Files of another user
 *        that the caller may not read are left out (ndmonlib mon_file_list, its BUGS.md M45).
 * @param n The door.
 * @param user The user whose files to list.
 * @param out Gets the files.
 * @param max Rows in out.
 * @param count Gets how many were written.
 * @param why Gets the reason on failure (ndmonlib's text, e.g. more files than max).
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_native_files(SxNative *n, const char *user, SxNativeFile *out, size_t max,
                    size_t *count, char *why, size_t whyn);

/**
 * @brief One file's rights: its access word, its owner and the letters the caller has.
 * @param n The door.
 * @param user The file's user.
 * @param name_type NAME:TYPE as sx_native_files gives it.
 * @param out Gets the rights.
 * @param why Gets the reason on failure.
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_native_file_rights(SxNative *n, const char *user, const char *name_type,
                          SxNativeRights *out, char *why, size_t whyn);

/**
 * @brief What SINTRAN III keeps about one file: size, pages, dates, times opened. A fact the
 *        file layer does not hold is SX_FACT_UNKNOWN with its reason; nothing is guessed.
 * @param n The door.
 * @param user The file's user.
 * @param name_type NAME:TYPE in full.
 * @param out Gets the facts.
 * @param why Gets the reason on failure (no such user or file, no read access, ndmonlib's
 *            own stop).
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_native_file_info(SxNative *n, const char *user, const char *name_type, SxNativeInfo *out,
                        char *why, size_t whyn);

/**
 * @brief A fact as text: the value, a date as YYYY-MM-DD HH:MM:SS (date facts), "never", or
 *        "unknown: <reason>".
 * @param f The fact.
 * @param is_date True for the three dates.
 * @param out Gets the text.
 * @param size Size of out.
 */
void sx_native_fact_text(const SxNativeFact *f, bool is_date, char *out, size_t size);

/**
 * @brief Run a job on the kernel thread with the door's session served (the other parts of the
 *        native door are made of this).
 * @return What the job returned; -1 also when the kernel did not answer.
 */
int sx_native_job(SxNative *n, int (*call)(void *), void *arg);

#endif /* NATIVE_H */
