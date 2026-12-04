/*
 * service_file.h - the service record file: <root>/SINTRANX/services/NAME.SRVC.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-rt-services.md section 2. One text file a service, one KEY=VALUE line a field:
 *
 *   NAME=SSH
 *   PROGRAM=SINTRANX:SSH
 *   START=BOOT
 *   AFTER=
 *
 * NAME and PROGRAM are required; START is BOOT, MANUAL or DISABLED (MANUAL when missing); AFTER
 * names services with commas between (none when missing or empty). Keys and values in any case;
 * an empty line is passed over; parity bits are left out. An unknown key, a key twice or a bad
 * value refuses the whole file, with the line. PROGRAM=SINTRANX:name is a part built into
 * sintranx (the ssh server is SINTRANX:SSH); other programs as services wait for the RT program
 * work of the plan (its V3).
 *
 * Where (owner, 2026-12-04): in the host folder SINTRANX/services/ in the SINTRAN root, beside
 * USERS.JSON - not in a SINTRAN user's folder. No SINTRAN program sees, lists or changes a
 * record, so the old "only SYSTEM may write it" check on the SINTRAN file rights has nothing to
 * look at any more; who may change a record is decided by the host file's own permissions and
 * by the Services tool's admin check. Records an older sintranx kept as SINTRAN files
 * (SYSTEM)NAME:SRVC are moved here once, by sx_service_files_open (the text copied unless a
 * record of that name is already here, then the SINTRAN file deleted through ndmonlib so its
 * side file and its pages in USERS.JSON go too).
 *
 * Threads: any thread. Open makes a session logged in as SYSTEM and moves old records on the
 * kernel thread; load and save are host file work on the caller's thread.
 */
#ifndef SX_SERVICE_FILE_H
#define SX_SERVICE_FILE_H

#include <stddef.h>

#include "run.h"
#include "services.h"

#define SX_SERVICE_FILE_TYPE "SRVC"
#define SX_SERVICE_FILE_MAX  4096 /* a longer file is refused */

/**
 * @brief Read the text of a record file. what is not in the file and is left as it was.
 * @param text The bytes.
 * @param n How many.
 * @param out Gets the fields; unchanged when refused.
 * @param why Gets the reason when refused: the line and what is wrong with it.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_service_record_text(const char *text, size_t n, SxServiceRecord *out, char *why,
                           size_t whyn);

/**
 * @brief Write a record as the text of its file, lines ended CR LF.
 * @param r The record.
 * @param text Gets the text, ended with a zero.
 * @param n Room in text.
 * @return Its length, or -1 when it does not fit or r is NULL.
 */
int sx_service_record_format(const SxServiceRecord *r, char *text, size_t n);

/**
 * @brief Read a record in its JSON form (the file NAME.json):
 *
 *   { "name": "SSH", "program": "SINTRANX:SSH", "start": "manual", "after": [],
 *     "parameters": { "port": "22", "address": "127.0.0.1" }, "comment": "" }
 *
 *        name and program are needed; start is boot, manual or disabled (manual when missing);
 *        after a list of service names; parameters an object of strings or whole numbers (a
 *        number is kept as its digits); comment a string. An unknown key, a wrong type or a bad
 *        value refuses the whole file. what is not in the file and is left as it was.
 * @param text The bytes.
 * @param n How many.
 * @param out Gets the fields; unchanged when refused.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_service_record_json(const char *text, size_t n, SxServiceRecord *out, char *why,
                           size_t whyn);

/**
 * @brief A record as the text of NAME.json, indented with two spaces, ended with a line end.
 * @param r The record.
 * @return The text (free it with free), or NULL when out of memory.
 */
char *sx_service_record_json_text(const SxServiceRecord *r);

/* Opaque: the record folder (and a SYSTEM session for moving old records). */
typedef struct SxServiceFiles SxServiceFiles;

/**
 * @brief The record folder, made when missing; old (SYSTEM)NAME:SRVC files moved into it.
 * @param r The runner; must outlive it.
 * @return The files, or NULL (no runner, out of memory, the folder cannot be made, no session).
 */
SxServiceFiles *sx_service_files_open(SxRunner *r);

/**
 * @brief End the session (NULL: nothing).
 * @param f The files.
 */
void sx_service_files_close(SxServiceFiles *f);

/**
 * @brief Read SINTRANX/services/NAME.SRVC.
 * @param f The files.
 * @param name The service.
 * @param out Gets the fields (sx_service_record_text); unchanged unless 1.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 1 read; 0 there is no such file; -1 refused: it cannot be read, it is too long, a bad
 *         line, or its NAME is not the file's name.
 */
int sx_service_files_load(SxServiceFiles *f, const char *name, SxServiceRecord *out, char *why,
                          size_t whyn);

/**
 * @brief Write SINTRANX/services/NAME.SRVC: the whole text to NAME.SRVC.new, then renamed over
 *        the old file, so a failed write leaves the old record as it was.
 * @param f The files.
 * @param r The record.
 * @param why Gets the reason when not written.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_service_files_save(SxServiceFiles *f, const SxServiceRecord *r, char *why, size_t whyn);

/**
 * @brief The store for the service manager (SxServiceStore.save): ctx is the SxServiceFiles.
 */
int sx_service_files_store(void *ctx, const SxServiceRecord *r, char *why, size_t whyn);

#endif /* SX_SERVICE_FILE_H */
