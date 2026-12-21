/*
 * sx_discs.h - the disc drives of sintranx: disc images mounted in drive units, and the host file
 * entry ndmonlib reads and writes files through (ndmonlib mon_host_files.h, MonDirectoryHost).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The design (nd-lang docs/entered-directories-2026-12-18.md, the owner's choice (b), 2026-12-18):
 * a disc image is MOUNTED in a drive unit first (the floppy put in the drive), and ENTER-DIRECTORY
 * then makes the directory on it available inside the ND-100 and ND-500 programs. The image is read
 * and written in place through the norskdata-ndfs C library (src/external/norskdata-ndfs); nothing is
 * copied out. The owner's words: two floppies, FLOPPY-DISC-1 units 0 and 1, and "unlimited" hard
 * disc mounts.
 *
 * Drives:
 *   FLOPPY-DISC-1  units 0 and 1. Lane 2 printed NO SUCH LOGICAL UNIT for unit 7 (nd-lang
 *                  core-round29-2026-12-14.md section 4, FLE1).
 *   DISC-SCSI-<n>  n from 1, any unit: a hard disc image. Lane 2 listed its SCSI pack as
 *                  "DISC-SCSI-1 UNIT 0".
 *
 * The file entry: a path under an entered disc's folder "ndfs:<slot>" (the host_root ndmonlib puts in
 * front of "<USER>/<NAME>.<TYPE>") is a file in that disc's image; every other path goes to
 * ndmonlib's built-in (a host folder). The main directory is the built-in's (the SINTRAN root).
 */
#ifndef SX_DISCS_H
#define SX_DISCS_H

#include <stddef.h>

#include "mon_host_files.h"

/* The floppy drive's name and its units, as SINTRAN names them. */
#define SX_DISC_FLOPPY "FLOPPY-DISC-1"
#define SX_DISC_FLOPPY_UNITS 2
/* At most this many images mounted at once (all drives). */
#define SX_DISC_MOUNTS_MAX 32

/**
 * @brief Put a disc image in a drive unit (the floppy in the drive). The image is opened to read and
 *        write; it must be an NDFS image.
 * @param device SX_DISC_FLOPPY or "DISC-SCSI-<n>".
 * @param unit   The unit: 0 or 1 for the floppy drive, 0 or more for a hard disc.
 * @param image  The image file on the host.
 * @return 0, or -1 and why (no such drive or unit, the unit holds an image, the image is not read).
 */
int sx_disc_mount(const char *device, int unit, const char *image, char *why, size_t why_max);

/**
 * @brief Take the image out of a drive unit. Refused while the directory on it is entered (SINTRAN
 *        has it in use; RELEASE-DIRECTORY first).
 * @return 0, or -1 and why.
 */
int sx_disc_unmount(const char *device, int unit, char *why, size_t why_max);

/**
 * @brief The image mounted in a unit, or NULL.
 */
const char *sx_disc_image(const char *device, int unit);

/**
 * @brief The drive units with an image, one a line: "<device> UNIT <n> : <image> : <directory name>",
 *        then " : ENTERED, DIR INDEX <i>" when entered; "no disc images mounted" when none.
 * @return 0, or -1 when out is too small (cut, NUL ended).
 */
int sx_discs_text(char *out, size_t outn);

/* The main pack by default: the lane-2 reference pack, entered as PACK-ONE on DISC-75MB-1 unit 0. */
#define SX_DISC_MAIN_DEVICE "DISC-75MB-1"
#define SX_DISC_MAIN_UNIT 0
#define SX_DISC_MAIN_NAME "PACK-ONE"

/**
 * @brief Which drive unit and directory name the root folder is (the owner's decision 2026-12-19: set per
 *        root, SINTRANX/settings/PACK.json). The main directory is listed under that name and drive, and
 *        ENTER-DIRECTORY of that unit answers as SINTRAN does for a unit already in use.
 * @param device A SINTRAN disc name with a number, e.g. "DISC-75MB-1" (not the floppy, not DISC-SCSI-<n>).
 * @param unit 0 to 7.
 * @param name The directory name: 1 to 16 characters, letters, digits and '-'.
 * @return 0, or -1 and why (nothing changed).
 */
int sx_discs_set_main_pack(const char *device, int unit, const char *name, char *why, size_t why_max);

/**
 * @brief The main pack's size in pages (the owner's decision 2026-12-21: set per root, the key "size_pages" of
 *        SINTRANX/settings/PACK.json). ndmonlib gives it as the directory's size (MonDirectoryInfo.size_pages):
 *        DIRECTORY-STATISTICS prints it after OUT OF, and 245B gives it. Without one, both stop by name.
 * @param pages 1 to MON_DIRECTORY_MAX_PAGES (2^30 - 1, read in the L07 DIRST carve). Lane 2's PACK-ONE: 36945.
 * @return 0, or -1 and why (nothing changed).
 */
int sx_discs_set_main_size(uint32_t pages, char *why, size_t why_max);

/**
 * @brief The file entry for ndmonlib (MonHostServices.directories). Set it before mon_init.
 */
const MonDirectoryHost *sx_discs_host(void);

/**
 * @brief Every image closed and every unit emptied (the end of the program, a test's end). Entered
 *        directories on them are forgotten.
 */
void sx_discs_reset(void);

#endif /* SX_DISCS_H */
