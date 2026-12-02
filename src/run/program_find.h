/*
 * program_find.h - the program file a typed name means, in one folder.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_PROGRAM_FIND_H
#define SX_PROGRAM_FIND_H

#include <stddef.h>

typedef enum
{
    SX_PROG_NONE = 0, /* no such program file */
    SX_PROG_ND100,    /* :PROG or :BPUN (or a file named exactly, not :DOM): nd100x */
    SX_PROG_ND500     /* :DOM: nd500x */
} SxProgKind;

/**
 * @brief Find the program file a typed name means, in one folder.
 *
 * The rule of the nd100x shell's RUN-PROGRAM (nd100x src/frontend/nd100x/nd100x_shell.c,
 * resolve_program_file), with :DOM added: names are compared without regard to case; a file
 * named exactly as typed wins, then NAME.BPUN, then NAME.PROG, then NAME.DOM. A side file
 * (NAME.TYPE.xat, the file rights of ndmonlib) is never a program.
 *
 * @param dir  The folder.
 * @param name The typed name.
 * @param out  Receives the host path of the file.
 * @param size Room in out.
 * @return The kind of program, or SX_PROG_NONE when no file matches or an argument is bad.
 */
SxProgKind sx_program_find(const char *dir, const char *name, char *out, size_t size);

/**
 * @brief Which CPU runs a program file: .DOM is ND-500, anything else ND-100.
 * @param path The file.
 * @return SX_PROG_ND500 or SX_PROG_ND100; SX_PROG_NONE when path is NULL.
 */
SxProgKind sx_program_kind(const char *path);

#endif /* SX_PROGRAM_FIND_H */
