/*
 * nativetext.h - text files for a native program: open for editing, save, make new, close.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Every call is a job on the kernel thread (native.h), made through ndmonlib's file layer, the
 * same that the monitor calls use, as the session's user. An open file is open with access
 * code 2 (random read or write) for as long as it is edited, so a second open of it in the same
 * session is refused with SINTRAN's 105B. ndmonlib keeps open files a session: another session
 * is NOT kept out (BUGS.md S17), so a save first reads the file again and refuses when it is no
 * longer what was opened.
 *
 * A save opens the file with access code 0 (sequential write), writes and closes: that is the
 * open whose close sets the file's length (ndmonlib close_host_file), 0 bytes too. The file
 * layer writes in place and has no "replace when complete", so the old bytes are put back when
 * a write fails, and the file is read again after each save to see that it holds what was
 * written; when putting back fails too, the reason says so. The file is closed and opened again
 * inside one kernel job, so no other program's call comes between.
 */
#ifndef NATIVETEXT_H
#define NATIVETEXT_H

#include "native.h"
#include "textform.h"

#define SX_NATIVE_SPEC_MAX (SX_NATIVE_USER_MAX + SX_NATIVE_FILE_MAX + 4) /* (USER)NAME:TYPE */
#define SX_NATIVE_WHY_MAX  512

/** A text file that is open for editing. */
typedef struct
{
    int number;                    /* its file number; 0: none open */
    char spec[SX_NATIVE_SPEC_MAX]; /* (USER)NAME:TYPE as the file is stored */
    SxTextForm form;
    uint8_t *bytes; /* the file as it was last read or written; owned here */
    size_t size;
} SxNativeText;

/**
 * @brief Open a text file for editing and read it.
 * @param n The door.
 * @param spec (USER)NAME:TYPE; no user: the session's; no type: SYMB. Abbreviated as in 50B.
 * @param max The most bytes the text may have.
 * @param f Gets the file; close it with sx_native_text_close. Nothing is open on refusal.
 * @param text Gets the text (SDL_free it).
 * @param length Gets its length.
 * @param why Gets the reason: SINTRAN's error text, or the case that is refused by name.
 * @return 0, or -1.
 */
int sx_native_text_open(SxNative *n, const char *spec, size_t max, SxNativeText *f,
                        uint8_t **text, size_t *length, char why[SX_NATIVE_WHY_MAX]);

/**
 * @brief Write the text to the open file, in the file's own form.
 * @return 0; -1 with why (f->number is 0 when the file could not be opened again after).
 */
int sx_native_text_save(SxNative *n, SxNativeText *f, const uint8_t *text, size_t length,
                        char why[SX_NATIVE_WHY_MAX]);

/**
 * @brief Make a new file in the session user's own directory, write the text and keep it open.
 * @param exists Gets true when it was refused because the file is there (SINTRAN's 076B).
 * @return 0, or -1 with why.
 */
int sx_native_text_create(SxNative *n, const char *spec, const uint8_t *text, size_t length,
                          SxNativeText *f, bool *exists, char why[SX_NATIVE_WHY_MAX]);

/** @brief Close the file and free what f holds (nothing open: nothing). */
void sx_native_text_close(SxNative *n, SxNativeText *f);

#endif /* NATIVETEXT_H */
