/*
 * line_editor.h - the sintranx shell's command line: a modern line editor with history and
 * TAB completion.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-01: the shell's own line is modern, not SINTRAN III's. Backspace and
 * Delete, arrow left and right, Home and End move and edit inside the line; arrow up and down
 * walk the history; TAB completes. A program the shell runs reads its terminal through
 * ndmonlib's SINTRAN III terminal driver instead, never through this editor.
 *
 * The editor only keeps state; it writes nothing. The shell draws the line from text, len and
 * pos after each key, and prints the candidates when a key answers SX_EDIT_LIST.
 *
 * A line is at most SX_EDIT_MAX characters so that the prompt and the line fit on one 80
 * column row; the shell does not wrap a line it is editing.
 *
 * No locks: one editor belongs to the one thread that runs that terminal's shell.
 */
#ifndef SX_LINE_EDITOR_H
#define SX_LINE_EDITOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SX_EDIT_MAX     78  /* characters in a line: prompt + line < 80 columns */
#define SX_HISTORY_MAX  100 /* lines kept in the history */
#define SX_CANDS_MAX    256 /* completion candidates kept for one TAB */

/**
 * Completion source: the names that can complete word. first is true when word is the first
 * word of the line (a command or a program), false for a later word (a file name). Writes up
 * to max pointers to names that stay valid until the next call, and returns how many it found
 * (which can be more than max).
 */
typedef size_t (*SxCompleteFn)(void *ctx, const char *word, bool first, const char **out,
                               size_t max);

typedef enum
{
    SX_EDIT_MORE = 0, /* the key was taken; the line goes on */
    SX_EDIT_DONE,     /* RETURN: the line is complete in text */
    SX_EDIT_LIST      /* TAB twice with several candidates: show cands[0..cand_count) */
} SxEditResult;

typedef struct
{
    char text[SX_EDIT_MAX + 1]; /* the line, NUL-terminated */
    size_t len;
    size_t pos; /* cursor: 0..len */

    char history[SX_HISTORY_MAX][SX_EDIT_MAX + 1]; /* history[0] is the oldest */
    size_t history_count;
    size_t browse;                 /* history line shown; history_count = the new line */
    char draft[SX_EDIT_MAX + 1];   /* the new line, kept while browsing the history */

    SxCompleteFn complete;
    void *complete_ctx;
    bool last_was_tab;
    const char *cands[SX_CANDS_MAX];
    size_t cand_count;
} SxEditor;

/**
 * @brief Make an editor with an empty history.
 * @param ed       The editor.
 * @param complete The completion source; NULL for no completion.
 * @param ctx      Passed to complete.
 */
void sx_editor_init(SxEditor *ed, SxCompleteFn complete, void *ctx);

/**
 * @brief Start a new empty line; the history stays.
 * @param ed The editor; NULL does nothing.
 */
void sx_editor_begin(SxEditor *ed);

/**
 * @brief Take one key.
 *
 * Printing characters (040..176) are put in at the cursor while the line has room.
 * Backspace (010) and DEL (177) remove the character left of the cursor; SX_KEY_DELETE the one
 * under it. SX_KEY_LEFT/RIGHT/HOME/END move the cursor. SX_KEY_UP/DOWN show the previous/next
 * history line; going down past the newest gives back the line that was being typed.
 * TAB completes the word before the cursor: one candidate replaces the word (a first word gets
 * a blank after it); several candidates extend the word to what they all start with, and a
 * second TAB in a row answers SX_EDIT_LIST. RETURN ends the line and puts it in the history
 * (not when empty or the same as the newest history line). Other keys are not taken.
 *
 * @param ed  The editor.
 * @param key The key: a byte 0..255 or an SX_KEY_ code from console.h.
 * @return SX_EDIT_DONE, SX_EDIT_LIST or SX_EDIT_MORE (also when ed is NULL).
 */
SxEditResult sx_editor_key(SxEditor *ed, int key);

#endif
