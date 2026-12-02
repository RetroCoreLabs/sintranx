/*
 * textedit.h - the text in a text area or text field: its bytes, cursor, selection and scroll.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The rules are src/docs/window-call-design.md section 18. Nothing here draws or locks. A column
 * is a character cell; TAB goes to the next column divisible by 8.
 */
#ifndef TEXTEDIT_H
#define TEXTEDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SX_TEXT_TAB 8
#define SX_TEXT_STEPS 100 /* steps undo keeps; their removed bytes together are at most max */

/** A change that can be taken back. */
typedef struct
{
    size_t at;
    size_t inserted;
    uint8_t *removed; /* owned; NULL when none */
    size_t removed_len;
    size_t start; /* the selection and cursor before it */
    size_t caret;
    bool typed; /* typed characters: the next one typed after them joins */
} SxTextStep;

typedef struct
{
    uint8_t *b; /* owned; NULL when nothing was ever put in */
    size_t len;
    size_t cap;
    size_t max;
    size_t start; /* where the selection was begun */
    size_t caret; /* where the cursor is; equal to start: nothing selected */
    size_t top;   /* the first line shown */
    size_t left;  /* the first column shown */
    size_t want;  /* the column moving up and down aims at */
    bool wanting; /* want is set: the last key moved up or down */
    bool many;    /* several lines */
    bool read_only;
    uint64_t serial; /* counts the changes */
    SxTextStep step[SX_TEXT_STEPS]; /* the oldest first */
    size_t steps;
    size_t removed; /* bytes the steps keep */
} SxText;

typedef enum
{
    SX_TEXT_NOT_TAKEN = 0,
    SX_TEXT_TAKEN, /* the text did not change */
    SX_TEXT_CHANGED,
    SX_TEXT_ENTER /* CR in a text of one line */
} SxTextKey;

/** @brief An empty text of at most max bytes; many: several lines (NULL: out of memory). */
SxText *sx_text_create(size_t max, bool many);

/** @brief Free a text (NULL: nothing). */
void sx_text_destroy(SxText *t);

/**
 * @brief Put n bytes in place of those from `from` up to `to` (from <= to <= len); one step of
 *        undo.
 * @return 0, or -1 with nothing changed: over max, or out of memory.
 */
int sx_text_replace(SxText *t, size_t from, size_t to, const uint8_t *bytes, size_t n);

/** @brief Put n bytes in place of the selection, the cursor after them, as sx_text_replace. */
int sx_text_put(SxText *t, const uint8_t *bytes, size_t n, size_t cols, size_t rows);

/** @brief Take back the last step; false: there is none. */
bool sx_text_undo(SxText *t, size_t cols, size_t rows);

/** @brief Forget the steps: nothing can be undone. */
void sx_text_forget(SxText *t);

/** @brief The ends of the selection, low to high; equal when nothing is selected. */
void sx_text_selection(const SxText *t, size_t *from, size_t *to);

/**
 * @brief A key (wincall.h SxWinKey and character) for a text that shows cols by rows cells.
 */
SxTextKey sx_text_key(SxText *t, uint16_t key, uint16_t character, uint16_t modifiers,
                      size_t cols, size_t rows);

/**
 * @brief Put the cursor at a cell of what is shown (below 0: before it), selecting to there when
 *        extend.
 */
void sx_text_point(SxText *t, int col, int row, bool extend, size_t cols, size_t rows);

/** @brief Scroll by lines (above 0: on), never past the ends. */
void sx_text_scroll(SxText *t, int lines, size_t rows);

/** @brief Scroll so that the cursor shows. */
void sx_text_follow(SxText *t, size_t cols, size_t rows);

/** @brief Where line `line` begins; false when there is no such line. */
bool sx_text_line(const SxText *t, size_t line, size_t *at);

/** @brief Where the line that begins at `at` ends (its line end, or the text's end). */
size_t sx_text_line_end(const SxText *t, size_t at);

#endif /* TEXTEDIT_H */
