/*
 * rowlist.c - the rows of a list element (see rowlist.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "rowlist.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "wincall.h"

SxRows *sx_rows_create(void)
{
    SxRows *l = SDL_calloc(1, sizeof *l);
    if (l != NULL)
    {
        l->chosen = -1;
    }
    return l;
}

void sx_rows_destroy(SxRows *l)
{
    if (l != NULL)
    {
        sx_rows_remove(l, 0, l->count);
        SDL_free(l->rows);
        SDL_free(l);
    }
}

int sx_rows_insert(SxRows *l, size_t at, uint8_t *text, size_t len)
{
    if (l->count == l->cap)
    {
        const size_t cap = (l->cap == 0) ? 16 : (l->cap * 2);
        SxRow *rows = SDL_realloc(l->rows, cap * sizeof *rows);
        if (rows == NULL)
        {
            return -1;
        }
        l->rows = rows;
        l->cap = cap;
    }
    memmove(&l->rows[at + 1], &l->rows[at], (l->count - at) * sizeof l->rows[0]);
    l->rows[at].text = text;
    l->rows[at].len = len;
    l->count++;
    if (l->chosen >= 0 && (size_t)l->chosen >= at)
    {
        l->chosen++;
    }
    return 0;
}

void sx_rows_remove(SxRows *l, size_t first, size_t n)
{
    if (n == 0)
    {
        return;
    }
    for (size_t i = first; i < first + n; i++)
    {
        SDL_free(l->rows[i].text);
    }
    memmove(&l->rows[first], &l->rows[first + n],
            (l->count - first - n) * sizeof l->rows[0]);
    l->count -= n;
    if (l->chosen >= 0 && (size_t)l->chosen >= first)
    {
        l->chosen = ((size_t)l->chosen < first + n) ? -1 : (l->chosen - (int)n);
    }
    if (l->top >= l->count)
    {
        l->top = (l->count > 0) ? (l->count - 1) : 0;
    }
}

void sx_rows_choose(SxRows *l, int row, size_t visible)
{
    l->chosen = row;
    if (row >= 0 && (size_t)row < l->top)
    {
        l->top = (size_t)row;
    }
    else if (row >= 0 && visible > 0 && (size_t)row >= l->top + visible)
    {
        l->top = (size_t)row - visible + 1;
    }
}

void sx_rows_scroll(SxRows *l, int by, size_t visible)
{
    const int64_t last = (l->count > visible) ? (int64_t)(l->count - visible) : 0;
    const int64_t to = (int64_t)l->top + by;
    l->top = (size_t)SDL_clamp(to, 0, last);
}

int sx_rows_key(const SxRows *l, uint16_t key, size_t visible)
{
    const int last = (int)l->count - 1;
    const int page = (visible > 1) ? (int)visible : 1;
    int to = l->chosen;
    switch (key)
    {
    case SX_WIN_KEY_UP:
        to = (l->chosen < 0) ? last : (l->chosen - 1);
        break;
    case SX_WIN_KEY_DOWN:
        to = l->chosen + 1;
        break;
    case SX_WIN_KEY_PAGE_UP:
        to = l->chosen - page;
        break;
    case SX_WIN_KEY_PAGE_DOWN:
        to = l->chosen + page;
        break;
    case SX_WIN_KEY_HOME:
        to = 0;
        break;
    case SX_WIN_KEY_END:
        to = last;
        break;
    default:
        return -2;
    }
    return (last < 0) ? -1 : SDL_clamp(to, 0, last);
}
