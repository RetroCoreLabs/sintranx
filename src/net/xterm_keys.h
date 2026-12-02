/*
 * xterm_keys.h - the bytes an xterm sends, as the keys of a sintranx terminal.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * As a desktop window gives them (app/main.c key_byte): BACKSPACE is 010 (an xterm sends 177),
 * the cursor and editing keys are the SX_KEY_ codes, and only 7-bit characters go through. Every
 * other escape sequence is dropped whole: its bytes would be ESCAPE to SINTRAN, which ends the
 * program. ESCAPE by itself is the ESCAPE key; it is told from the start of a sequence by what
 * follows it at once, so the caller says when nothing did (sx_xterm_idle).
 */
#ifndef SX_XTERM_KEYS_H
#define SX_XTERM_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#define SX_XTERM_ESC_MS 50u /* after this long with nothing behind it, ESC is the ESCAPE key */

typedef struct
{
    bool lf_is_return; /* input that is no terminal's: LF ends a line */
    int state;         /* 0 plain; 1 after ESC; 2 in a CSI; 3 after ESC O */
    unsigned number;   /* the CSI's first number */
    bool second;       /* past its first ; */
    bool last_cr;      /* for lf_is_return: CR LF is one RETURN */
} SxXterm;

/**
 * @brief One byte from the client.
 * @param x The state; zeroed before the first byte.
 * @param byte The byte.
 * @param out Gets the keys, at most two.
 * @return How many keys: 0, 1 or 2.
 */
int sx_xterm_byte(SxXterm *x, uint8_t byte, uint16_t *out);

/** @brief Nothing came for SX_XTERM_ESC_MS: is there an ESC that is the ESCAPE key? If so it is
 *         taken (the caller types 033). */
bool sx_xterm_idle(SxXterm *x);

#endif /* SX_XTERM_KEYS_H */
