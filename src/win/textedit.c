/*
 * textedit.c - the text in a text area or text field (see textedit.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "textedit.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "wincall.h"

#define LINE_END 012
#define CTRL_A   001

SxText *sx_text_create(size_t max, bool many)
{
    SxText *t = SDL_calloc(1, sizeof *t);
    if (t != NULL)
    {
        t->max = max;
        t->many = many;
    }
    return t;
}

void sx_text_destroy(SxText *t)
{
    if (t != NULL)
    {
        sx_text_forget(t);
        SDL_free(t->b);
        SDL_free(t);
    }
}

/* Where a position is after from..to became n bytes. */
static size_t moved(size_t at, size_t from, size_t to, size_t n)
{
    if (at <= from)
    {
        return at;
    }
    return (at >= to) ? (at - (to - from) + n) : (from + n);
}

/* Put the bytes in, with no step of undo. */
static int splice(SxText *t, size_t from, size_t to, const uint8_t *bytes, size_t n)
{
    const size_t kept = t->len - (to - from);
    if (n > t->max || kept > t->max - n)
    {
        return -1;
    }
    const size_t len = kept + n;
    if (len > t->cap)
    {
        size_t cap = (t->cap < 64) ? 64 : t->cap;
        while (cap < len)
        {
            cap *= 2;
        }
        uint8_t *b = SDL_realloc(t->b, cap);
        if (b == NULL)
        {
            return -1;
        }
        t->b = b;
        t->cap = cap;
    }
    if (len > 0)
    {
        memmove(t->b + from + n, t->b + to, t->len - to);
        if (n > 0)
        {
            memcpy(t->b + from, bytes, n);
        }
    }
    t->len = len;
    t->start = moved(t->start, from, to, n);
    t->caret = moved(t->caret, from, to, n);
    t->wanting = false;
    size_t at = 0;
    if (!sx_text_line(t, t->top, &at))
    {
        t->top = 0; /* the line at the top is gone */
    }
    t->serial++;
    return 0;
}

/* ---- undo ---- */

static void drop_oldest(SxText *t)
{
    t->removed -= t->step[0].removed_len;
    SDL_free(t->step[0].removed);
    t->steps--;
    memmove(&t->step[0], &t->step[1], t->steps * sizeof t->step[0]);
}

void sx_text_forget(SxText *t)
{
    while (t->steps > 0)
    {
        t->steps--;
        SDL_free(t->step[t->steps].removed);
    }
    t->removed = 0;
}

/* A change and its step; typed: one typed character, which joins those typed just before it. */
static int change(SxText *t, size_t from, size_t to, const uint8_t *bytes, size_t n, bool typed)
{
    if (from == to && n == 0)
    {
        return 0;
    }
    SxTextStep *last = (t->steps > 0) ? &t->step[t->steps - 1] : NULL;
    const bool joins = typed && from == to && last != NULL && last->typed &&
                       last->at + last->inserted == from;
    SxTextStep s = {from, n, NULL, to - from, t->start, t->caret, typed};
    if (to > from)
    {
        s.removed = SDL_malloc(to - from);
        if (s.removed == NULL)
        {
            return -1;
        }
        memcpy(s.removed, t->b + from, to - from);
    }
    if (splice(t, from, to, bytes, n) != 0)
    {
        SDL_free(s.removed);
        return -1;
    }
    if (joins)
    {
        last->inserted += n;
        return 0;
    }
    while (t->steps == SX_TEXT_STEPS || t->removed + s.removed_len > t->max)
    {
        drop_oldest(t); /* one step removes at most max bytes: it ends with none left */
    }
    t->step[t->steps++] = s;
    t->removed += s.removed_len;
    return 0;
}

int sx_text_replace(SxText *t, size_t from, size_t to, const uint8_t *bytes, size_t n)
{
    return change(t, from, to, bytes, n, false);
}

bool sx_text_undo(SxText *t, size_t cols, size_t rows)
{
    if (t->steps == 0)
    {
        return false;
    }
    const SxTextStep s = t->step[t->steps - 1];
    if (splice(t, s.at, s.at + s.inserted, s.removed, s.removed_len) != 0)
    {
        return false; /* cannot be: the bytes were there before */
    }
    t->steps--;
    t->removed -= s.removed_len;
    SDL_free(s.removed);
    t->start = s.start;
    t->caret = s.caret;
    sx_text_follow(t, cols, rows);
    return true;
}

/* ---- lines and columns ---- */

size_t sx_text_line_end(const SxText *t, size_t at)
{
    const uint8_t *p = (at < t->len) ? memchr(t->b + at, LINE_END, t->len - at) : NULL;
    return (p != NULL) ? (size_t)(p - t->b) : t->len;
}

bool sx_text_line(const SxText *t, size_t line, size_t *at)
{
    size_t p = 0;
    for (; line > 0; line--)
    {
        p = sx_text_line_end(t, p);
        if (p == t->len)
        {
            return false;
        }
        p++;
    }
    *at = p;
    return true;
}

static size_t line_start(const SxText *t, size_t at)
{
    while (at > 0 && t->b[at - 1] != LINE_END)
    {
        at--;
    }
    return at;
}

/* How many line ends lie before `at`. */
static size_t line_of(const SxText *t, size_t at)
{
    size_t n = 0;
    for (size_t p = sx_text_line_end(t, 0); p < at; p = sx_text_line_end(t, p + 1))
    {
        n++;
    }
    return n;
}

static size_t next_column(size_t col, uint8_t c)
{
    return (c == 011) ? (((col / SX_TEXT_TAB) + 1) * SX_TEXT_TAB) : (col + 1);
}

static size_t column_of(const SxText *t, size_t at)
{
    size_t col = 0;
    for (size_t p = line_start(t, at); p < at; p++)
    {
        col = next_column(col, t->b[p]);
    }
    return col;
}

/* The last position of the line at `start` that is at or before a column. */
static size_t at_column(const SxText *t, size_t start, size_t col)
{
    const size_t end = sx_text_line_end(t, start);
    size_t c = 0;
    size_t p = start;
    while (p < end && next_column(c, t->b[p]) <= col)
    {
        c = next_column(c, t->b[p]);
        p++;
    }
    return p;
}

/* ---- scroll ---- */

void sx_text_follow(SxText *t, size_t cols, size_t rows)
{
    const size_t line = line_of(t, t->caret);
    const size_t col = column_of(t, t->caret);
    if (line < t->top)
    {
        t->top = line;
    }
    else if (rows > 0 && line >= t->top + rows)
    {
        t->top = line - rows + 1;
    }
    if (col < t->left)
    {
        t->left = col;
    }
    else if (cols > 0 && col >= t->left + cols)
    {
        t->left = col - cols + 1;
    }
}

void sx_text_scroll(SxText *t, int lines, size_t rows)
{
    const size_t count = line_of(t, t->len) + 1;
    const size_t last = (count > rows) ? (count - rows) : 0;
    const size_t by = (size_t)((lines < 0) ? -(int64_t)lines : (int64_t)lines);
    if (lines < 0)
    {
        t->top = (t->top > by) ? (t->top - by) : 0;
    }
    else if (t->top < last)
    {
        t->top = (by < last - t->top) ? (t->top + by) : last;
    }
}

/* ---- the cursor ---- */

static void go(SxText *t, size_t at, bool extend)
{
    t->caret = at;
    if (!extend)
    {
        t->start = at;
    }
}

/* Move the cursor by lines, aiming at the column the first such move began in. */
static void go_lines(SxText *t, bool down, size_t lines, bool extend)
{
    if (!t->wanting)
    {
        t->want = column_of(t, t->caret);
        t->wanting = true;
    }
    const size_t now = line_of(t, t->caret);
    const size_t last = line_of(t, t->len);
    size_t to = 0;
    if (down)
    {
        to = (lines < last - now) ? (now + lines) : last;
    }
    else
    {
        to = (now > lines) ? (now - lines) : 0;
    }
    size_t at = 0;
    if (to != now && sx_text_line(t, to, &at))
    {
        go(t, at_column(t, at, t->want), extend);
    }
    else
    {
        go(t, t->caret, extend);
    }
}

void sx_text_point(SxText *t, int col, int row, bool extend, size_t cols, size_t rows)
{
    const size_t last = line_of(t, t->len);
    size_t line = t->top;
    if (row < 0)
    {
        line = (line > 0) ? (line - 1) : 0;
    }
    else
    {
        line += (size_t)row;
    }
    line = (line > last) ? last : line;
    size_t column = t->left;
    if (col < 0)
    {
        column = (column > 0) ? (column - 1) : 0;
    }
    else
    {
        column += (size_t)col;
    }
    size_t at = 0;
    if (sx_text_line(t, line, &at))
    {
        go(t, at_column(t, at, column), extend);
    }
    t->wanting = false;
    sx_text_follow(t, cols, rows);
}

static size_t low(const SxText *t)
{
    return (t->start < t->caret) ? t->start : t->caret;
}

static size_t high(const SxText *t)
{
    return (t->start < t->caret) ? t->caret : t->start;
}

void sx_text_selection(const SxText *t, size_t *from, size_t *to)
{
    *from = low(t);
    *to = high(t);
}

int sx_text_put(SxText *t, const uint8_t *bytes, size_t n, size_t cols, size_t rows)
{
    const size_t from = low(t);
    if (change(t, from, high(t), bytes, n, false) != 0)
    {
        return -1;
    }
    go(t, from + n, false);
    sx_text_follow(t, cols, rows);
    return 0;
}

/* ---- keys ---- */

/* A moving key; false when it is not one. */
static bool move_key(SxText *t, uint16_t key, uint16_t modifiers, size_t rows)
{
    const bool extend = (modifiers & SX_WIN_MOD_SHIFT) != 0;
    const bool whole = (modifiers & SX_WIN_MOD_CTRL) != 0;
    const bool ends = !extend && t->start != t->caret; /* an arrow ends the selection */
    const size_t start = line_start(t, t->caret);
    const size_t page = (rows > 1) ? rows : 1;
    if (key == SX_WIN_KEY_UP || key == SX_WIN_KEY_PAGE_UP)
    {
        go_lines(t, false, (key == SX_WIN_KEY_UP) ? 1 : page, extend);
        return true;
    }
    if (key == SX_WIN_KEY_DOWN || key == SX_WIN_KEY_PAGE_DOWN)
    {
        go_lines(t, true, (key == SX_WIN_KEY_DOWN) ? 1 : page, extend);
        return true;
    }
    t->wanting = false;
    switch (key)
    {
    case SX_WIN_KEY_LEFT:
        go(t, ends ? low(t) : ((t->caret > 0) ? (t->caret - 1) : 0), extend);
        return true;
    case SX_WIN_KEY_RIGHT:
        go(t, ends ? high(t) : ((t->caret < t->len) ? (t->caret + 1) : t->len), extend);
        return true;
    case SX_WIN_KEY_HOME:
        go(t, whole ? 0 : start, extend);
        return true;
    case SX_WIN_KEY_END:
        go(t, whole ? t->len : sx_text_line_end(t, start), extend);
        return true;
    default:
        return false;
    }
}

/* Put n bytes in place of the selection, or of from..to when nothing is selected. */
static SxTextKey put(SxText *t, size_t from, size_t to, const uint8_t *bytes, size_t n)
{
    if (t->start != t->caret)
    {
        from = low(t);
        to = high(t);
    }
    t->wanting = false;
    const bool typed = (n == 1 && bytes[0] != LINE_END);
    if (t->read_only || (from == to && n == 0) || change(t, from, to, bytes, n, typed) != 0)
    {
        return SX_TEXT_TAKEN;
    }
    go(t, from + n, false);
    return SX_TEXT_CHANGED;
}

static SxTextKey character_key(SxText *t, uint16_t character, uint16_t modifiers)
{
    const size_t at = t->caret;
    uint8_t c = (uint8_t)character;
    if (character >= 040 && character <= 0xFFu && character != 0177 &&
        (character < 0200 || character >= 0240))
    {
        return put(t, at, at, &c, 1);
    }
    if (character == CTRL_A && modifiers == SX_WIN_MOD_CTRL)
    {
        t->start = 0;
        go(t, t->len, true);
        t->wanting = false;
        return SX_TEXT_TAKEN;
    }
    if ((modifiers & SX_WIN_MOD_CTRL) != 0)
    {
        return SX_TEXT_NOT_TAKEN;
    }
    switch (character)
    {
    case 010:
        return put(t, (at > 0) ? (at - 1) : 0, at, NULL, 0);
    case 011:
        return t->many ? put(t, at, at, &c, 1) : SX_TEXT_NOT_TAKEN;
    case 015:
        c = LINE_END;
        return t->many ? put(t, at, at, &c, 1) : SX_TEXT_ENTER;
    default:
        return SX_TEXT_NOT_TAKEN;
    }
}

SxTextKey sx_text_key(SxText *t, uint16_t key, uint16_t character, uint16_t modifiers,
                      size_t cols, size_t rows)
{
    SxTextKey got = SX_TEXT_NOT_TAKEN;
    if (key == 0)
    {
        got = character_key(t, character, modifiers);
    }
    else if (key == SX_WIN_KEY_DELETE)
    {
        got = put(t, t->caret, (t->caret < t->len) ? (t->caret + 1) : t->len, NULL, 0);
    }
    else if (move_key(t, key, modifiers, rows))
    {
        got = SX_TEXT_TAKEN;
    }
    if (got != SX_TEXT_NOT_TAKEN)
    {
        sx_text_follow(t, cols, rows);
    }
    return got;
}
