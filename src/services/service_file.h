/*
 * service_file.h - the service record as a SINTRAN file: (SYSTEM)NAME:SRVC.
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
 * Who may write it: as (SYSTEM)SSH:SXCF, the file counts only when no user but SYSTEM may write,
 * append to or delete it (session/system_file.h); else it is refused by name. A record this file
 * writes is made with own RWACD and nothing for friends and public (ndmonlib
 * mon_file_create_private).
 *
 * Threads: the text functions on any thread. The file functions make a kernel job each, in a
 * session of their own logged in as SYSTEM.
 */
#ifndef SX_SERVICE_FILE_H
#define SX_SERVICE_FILE_H

#include <stddef.h>

#include "run.h"
#include "services.h"

#define SX_SERVICE_FILE_TYPE "SRVC"
#define SX_SERVICE_FILE_MAX  1024 /* a longer file is refused */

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

/* Opaque: a SYSTEM session for the record files. */
typedef struct SxServiceFiles SxServiceFiles;

/**
 * @brief A session logged in as SYSTEM, for reading and writing record files.
 * @param r The runner; must outlive it.
 * @return The files, or NULL (no runner, out of memory, no session).
 */
SxServiceFiles *sx_service_files_open(SxRunner *r);

/**
 * @brief End the session (NULL: nothing).
 * @param f The files.
 */
void sx_service_files_close(SxServiceFiles *f);

/**
 * @brief Read (SYSTEM)NAME:SRVC.
 * @param f The files.
 * @param name The service.
 * @param out Gets the fields (sx_service_record_text); unchanged unless 1.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 1 read; 0 there is no such file; -1 refused: others may write it, it cannot be read,
 *         a bad line, or its NAME is not the file's name.
 */
int sx_service_files_load(SxServiceFiles *f, const char *name, SxServiceRecord *out, char *why,
                          size_t whyn);

/**
 * @brief Write (SYSTEM)NAME:SRVC: made again, with own RWACD and nothing for friends and public.
 *        The old file is deleted first; when the new one cannot be made after that, why says so.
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
