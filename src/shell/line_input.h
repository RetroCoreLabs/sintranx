/*
 * line_input.h - read one command line key by key, with SINTRAN III's line editing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The editing keys come from the SINTRAN III Users Guide (ND-60.050.06, section "The Second
 * Command"; NDInsight Reference-Manuals): CONTROL A deletes one character, CONTROL Q deletes
 * the whole line. The same two keys are named for the command reader GCOM in the SINTRAN III
 * System Documentation (ND-60062-01D, "GCOM - Get Command Line").
 *
 * The echo of CONTROL A is the byte 001 itself: measured on SINTRAN III for a file name read
 * by MON 50B (ndmonlib src/handlers/mon_50B_OpenFile.c, "ctrl-A takes back the byte before
 * it (echoed as the byte 001B)"). That the command line echoes it the same way is not
 * measured (src/docs/BUGS.md S2). The echo of CONTROL Q and of RETURN on the command line are
 * not measured either (S2): nothing is echoed for them here.
 *
 * No locks: one line belongs to the one thread that runs that terminal's shell.
 */
#ifndef SX_LINE_INPUT_H
#define SX_LINE_INPUT_H

#include <stddef.h>
#include <stdint.h>

#define SX_LINE_MAX 256 /* characters kept per command line; more are not taken */

#define SX_KEY_CTRL_A 0x01u /* delete one character */
#define SX_KEY_CTRL_Q 0x11u /* delete the whole line */
#define SX_KEY_CR     0x0Du /* end of the line */

typedef struct
{
    char text[SX_LINE_MAX + 1]; /* the line so far, NUL-terminated */
    size_t len;
} SxLine;

/* Where the echo goes: the terminal's output. */
typedef void (*SxEchoFn)(void *ctx, const char *bytes, size_t len);

typedef enum
{
    SX_LINE_MORE = 0, /* the key was taken; the line goes on */
    SX_LINE_DONE = 1  /* RETURN: the line is complete in text */
} SxLineState;

/**
 * @brief Start an empty line.
 * @param line The line; NULL does nothing.
 */
void sx_line_clear(SxLine *line);

/**
 * @brief Take one key into the line and echo it.
 *
 * A printing character (040..176) is added and echoed while there is room; with no room it
 * is dropped and not echoed. CONTROL A removes the last character (nothing on an empty line)
 * and echoes 001. CONTROL Q empties the line. RETURN ends it. Other control bytes are not
 * taken and not echoed. The parity bit is dropped first.
 *
 * @param line The line.
 * @param key  The byte typed.
 * @param echo Where the echo goes; NULL for no echo.
 * @param ctx  Passed to echo.
 * @return SX_LINE_DONE after RETURN, SX_LINE_MORE otherwise (also when line is NULL).
 */
SxLineState sx_line_key(SxLine *line, uint8_t key, SxEchoFn echo, void *ctx);

#endif
