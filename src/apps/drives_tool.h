/*
 * drives_tool.h - "Disc drives", the window that changes floppies and disc images: a native program
 * whose window is made through MON 175B (window-call-design.md), as the Terminals tool's is
 * (terminals_tool.h). It lists the drive units and puts an image in a unit or takes it out, through
 * sx_drives_call - the same function the MCP tools disc_list, disc_mount and disc_unmount call.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The rows: FLOPPY-DISC-1 units 0 and 1 always (empty or with their image), then every other unit
 * with an image in it (DISC-SCSI-<n>), each as host/sx_discs.h sx_discs_text gives it.
 *
 * Threads: the program's own thread for the window; the drives are read and changed on the kernel
 * thread, where ndmonlib's file calls read them.
 */
#ifndef DRIVES_TOOL_H
#define DRIVES_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"

#define SX_DRIVES_ROW_MAX 640 /* one row: a device, its unit, the image's path, the directory */

/**
 * @brief The disc drives on the kernel thread: the code of the MCP tools disc_* and of this window.
 * @param r The runner (its kernel thread changes the drives).
 * @param action "list" (out gets sx_discs_text), "mount" (image into device unit) or "unmount".
 * @param device SX_DISC_FLOPPY or "DISC-SCSI-<n>" (mount, unmount).
 * @param unit The unit (mount, unmount).
 * @param image The image file's path on the host (mount).
 * @param out Gets the list, what was done, or why it was refused.
 * @param outn Room in out.
 * @return 0 done; -1 refused (out says why).
 */
int sx_drives_call(SxRunner *r, const char *action, const char *device, int unit, const char *image, char *out,
                   size_t outn);

/**
 * @brief The rows of the list (see above).
 * @param r The runner.
 * @param rows Gets the rows.
 * @param max Room in rows (at least SX_DISC_FLOPPY_UNITS).
 * @return How many rows; 0 when the kernel did not run the read.
 */
size_t sx_drives_rows(SxRunner *r, char rows[][SX_DRIVES_ROW_MAX], size_t max);

/**
 * @brief The device and unit a row names (its start, "<DEVICE> UNIT <n>").
 * @return 0, or -1 when the row does not start so.
 */
int sx_drives_row_unit(const char *row, char *device, size_t device_max, int *unit);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Disc drives"; the host
 *        given to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_drives_tool_program(void);

#endif /* DRIVES_TOOL_H */
