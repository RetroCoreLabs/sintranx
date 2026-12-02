/*
 * textform.h - a SINTRAN text file's bytes and the text an editor shows: parity and line ends.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The bytes are as the monitor calls give them (ndmonlib docs/parity.md): a flagged file and a
 * raw text file both come with even parity in bit 7. The text has 7-bit characters, TAB (11
 * octal) and 12 octal as line end, what a 175B text area takes. Nothing is cut or changed: a
 * file these rules cannot give back byte for byte is refused.
 */
#ifndef TEXTFORM_H
#define TEXTFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** How a file ends its lines. */
typedef enum
{
    SX_LINE_END_CRLF = 0, /* also a file with no line end: 395 of 400 ND text files have CR LF */
    SX_LINE_END_CR,
    SX_LINE_END_LF
} SxLineEnd;

/** What it takes to give a file's bytes back. */
typedef struct
{
    bool parity; /* even parity in bit 7; false: bit 7 clear in every byte */
    bool unsure; /* a raw file that is both (only characters with an even number of ones): text
                    that the two would store differently is refused at save */
    SxLineEnd end;
} SxTextForm;

/** @brief The form of a new file: even parity, CR LF. */
SxTextForm sx_text_form_new(void);

/**
 * @brief A file's bytes to text.
 * @param bytes The file.
 * @param n Its length.
 * @param flagged The file has the flag ndfs.parity: its bytes have even parity.
 * @param max The most bytes the text may have.
 * @param form Gets the file's form.
 * @param text Gets the text (SDL_free it; never NULL on success).
 * @param length Gets the text's length.
 * @param why Gets the reason on refusal.
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_text_decode(const uint8_t *bytes, size_t n, bool flagged, size_t max, SxTextForm *form,
                   uint8_t **text, size_t *length, char *why, size_t whyn);

/**
 * @brief Text to a file's bytes.
 * @return 0, or -1 with the line and column of the character a file cannot hold in why.
 */
int sx_text_encode(const uint8_t *text, size_t length, SxTextForm form, uint8_t **bytes,
                   size_t *n, char *why, size_t whyn);

#endif /* TEXTFORM_H */
