/*
 * rowlist.h - the rows of a list element: their texts, the chosen row and the scroll.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The rules are src/docs/window-call-design.md section 18. Nothing here draws or locks.
 */
#ifndef ROWLIST_H
#define ROWLIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint8_t *text; /* owned; NULL when empty */
    size_t len;
} SxRow;

typedef struct
{
    SxRow *rows;
    size_t count;
    size_t cap;
    size_t top;  /* the first row shown */
    int chosen;  /* -1 none */
} SxRows;

/** @brief An empty list (NULL: out of memory). */
SxRows *sx_rows_create(void);

/** @brief Free a list and its rows (NULL: nothing). */
void sx_rows_destroy(SxRows *l);

/**
 * @brief Put a row in before row `at` (at <= count); takes over the text.
 * @return 0, or -1 (out of memory; the text is still the caller's).
 */
int sx_rows_insert(SxRows *l, size_t at, uint8_t *text, size_t len);

/** @brief Take out n rows from `first` (first + n <= count). */
void sx_rows_remove(SxRows *l, size_t first, size_t n);

/** @brief Choose a row (-1 none) and scroll so that it shows among `visible` rows. */
void sx_rows_choose(SxRows *l, int row, size_t visible);

/** @brief Scroll by rows (above 0: on), never past the ends. */
void sx_rows_scroll(SxRows *l, int by, size_t visible);

/** @brief The row a moving key (wincall.h SxWinKey) goes to, or -2 for another key. */
int sx_rows_key(const SxRows *l, uint16_t key, size_t visible);

#endif /* ROWLIST_H */
