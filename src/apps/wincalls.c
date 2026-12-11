/*
 * wincalls.c - MON 175B for a native program (see wincalls.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "wincalls.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

static void start(SxCalls *c, SxWinFunction f, uint32_t size)
{
    memset(c->memory, 0, SX_WIN_BLOCK_MAX);
    sx_win_put16(&c->memory[SX_WB_FUNCTION], (uint16_t)f);
    sx_win_put16(&c->memory[SX_WB_VERSION], SX_WIN_VERSION);
    sx_win_put32(&c->memory[SX_WB_SIZE], size);
}

static int call(SxCalls *c)
{
    return sx_win_mon175(c->w, c->number, c->mem, 0);
}

static void put32(SxCalls *c, size_t at, uint32_t v)
{
    sx_win_put32(&c->memory[at], v);
}

/* The text, its address and its length (right after the address in every block). */
static void put_bytes(SxCalls *c, size_t address_at, const void *bytes, size_t n)
{
    if (n > 0)
    {
        memcpy(&c->memory[SX_CALLS_TEXT_AT], bytes, n);
    }
    put32(c, address_at, SX_CALLS_TEXT_AT);
    sx_win_put16(&c->memory[address_at + 4], (uint16_t)n);
}

/* A native program's texts are UTF-8 C strings; the window call takes 8-bit text, one byte a
 * character cell (ui.h, sx_ui_from_utf8). Every native tool's title, label, button and list row
 * comes through here. Guest programs' 175B texts are 8-bit already and do not. */
static void put_text(SxCalls *c, size_t address_at, const char *text)
{
    const size_t n = sx_ui_from_utf8(&c->memory[SX_CALLS_TEXT_AT], SX_WIN_TEXT_MAX, text);
    put32(c, address_at, SX_CALLS_TEXT_AT);
    sx_win_put16(&c->memory[address_at + 4], (uint16_t)n);
}

uint32_t sx_calls_open(SxCalls *c, int w, int h, uint16_t flags, const char *title)
{
    start(c, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE);
    sx_win_put16(&c->memory[SX_WB_OPEN_W], (uint16_t)w);
    sx_win_put16(&c->memory[SX_WB_OPEN_H], (uint16_t)h);
    sx_win_put16(&c->memory[SX_WB_OPEN_FLAGS], flags);
    put_text(c, SX_WB_OPEN_TITLE, title);
    return (call(c) == SX_WIN_OK) ? sx_win_get32(&c->memory[SX_WB_OPEN_HANDLE]) : 0;
}

void sx_calls_close(SxCalls *c, uint32_t window)
{
    start(c, SX_WIN_CLOSE_WINDOW, SX_WB_CLOSE_SIZE);
    put32(c, SX_WB_CLOSE_HANDLE, window);
    (void)call(c); /* refused only when the program is being stopped: closed then anyway */
}

void sx_calls_refuse_close(SxCalls *c, uint32_t window)
{
    start(c, SX_WIN_REFUSE_CLOSE, SX_WB_REFUSE_SIZE);
    put32(c, SX_WB_REFUSE_HANDLE, window);
    (void)call(c); /* refused only when the window is gone or the program is being stopped */
}

void sx_calls_title(SxCalls *c, uint32_t window, const char *title)
{
    start(c, SX_WIN_SET_TITLE, SX_WB_TITLE_SIZE);
    put32(c, SX_WB_TITLE_WINDOW, window);
    put_text(c, SX_WB_TITLE_TEXT, title);
    (void)call(c); /* a refusal leaves the old title */
}

uint32_t sx_calls_create(SxCalls *c, SxWinElementKind kind, uint32_t parent, SxRect r,
                         const char *text)
{
    start(c, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE);
    sx_win_put16(&c->memory[SX_WB_CREATE_KIND], (uint16_t)kind);
    put32(c, SX_WB_CREATE_PARENT, parent);
    sx_win_put16(&c->memory[SX_WB_CREATE_X], (uint16_t)r.x);
    sx_win_put16(&c->memory[SX_WB_CREATE_Y], (uint16_t)r.y);
    sx_win_put16(&c->memory[SX_WB_CREATE_W], (uint16_t)r.w);
    sx_win_put16(&c->memory[SX_WB_CREATE_H], (uint16_t)r.h);
    put_text(c, SX_WB_CREATE_TEXT, text);
    return (call(c) == SX_WIN_OK) ? sx_win_get32(&c->memory[SX_WB_CREATE_HANDLE]) : 0;
}

void sx_calls_set_text(SxCalls *c, uint32_t handle, const char *text)
{
    start(c, SX_WIN_SET_TEXT, SX_WB_SETTEXT_SIZE);
    put32(c, SX_WB_SETTEXT_HANDLE, handle);
    put_text(c, SX_WB_SETTEXT_TEXT, text);
    (void)call(c); /* a refusal leaves the old text */
}

void sx_calls_get_text(SxCalls *c, uint32_t field, char *out, size_t size)
{
    start(c, SX_WIN_GET_TEXT, SX_WB_GETTEXT_SIZE);
    put32(c, SX_WB_GETTEXT_HANDLE, field);
    put32(c, SX_WB_GETTEXT_TO, SX_CALLS_TEXT_AT);
    sx_win_put16(&c->memory[SX_WB_GETTEXT_ROOM], SX_WIN_TEXT_MAX);
    size_t n = 0;
    if (call(c) == SX_WIN_OK)
    {
        n = SDL_min((size_t)sx_win_get16(&c->memory[SX_WB_GETTEXT_LEN]), size - 1);
    }
    memcpy(out, &c->memory[SX_CALLS_TEXT_AT], n);
    out[n] = '\0';
}

int sx_calls_set(SxCalls *c, uint32_t handle, SxWinProperty property, uint32_t value)
{
    start(c, SX_WIN_SET_PROPERTY, SX_WB_PROP_SIZE);
    put32(c, SX_WB_PROP_HANDLE, handle);
    sx_win_put16(&c->memory[SX_WB_PROP_NUMBER], (uint16_t)property);
    put32(c, SX_WB_PROP_VALUE, value);
    return call(c);
}

uint32_t sx_calls_get(SxCalls *c, uint32_t handle, SxWinProperty property)
{
    start(c, SX_WIN_GET_PROPERTY, SX_WB_PROP_SIZE);
    put32(c, SX_WB_PROP_HANDLE, handle);
    sx_win_put16(&c->memory[SX_WB_PROP_NUMBER], (uint16_t)property);
    return (call(c) == SX_WIN_OK) ? sx_win_get32(&c->memory[SX_WB_PROP_VALUE]) : 0;
}

int sx_calls_edit(SxCalls *c, uint32_t handle, SxWinEdit edit)
{
    start(c, SX_WIN_EDIT_TEXT, SX_WB_EDIT_SIZE);
    put32(c, SX_WB_EDIT_HANDLE, handle);
    sx_win_put16(&c->memory[SX_WB_EDIT_EDIT], (uint16_t)edit);
    return call(c);
}

/* Replace the bytes from start up to end of a text area. */
static int replace(SxCalls *c, uint32_t area, uint32_t from, uint32_t to, const uint8_t *text,
                   size_t n)
{
    start(c, SX_WIN_REPLACE_TEXT, SX_WB_REPLACE_SIZE);
    put32(c, SX_WB_REPLACE_HANDLE, area);
    put32(c, SX_WB_REPLACE_START, from);
    put32(c, SX_WB_REPLACE_END, to);
    put_bytes(c, SX_WB_REPLACE_TEXT, text, n);
    return call(c);
}

int sx_calls_put_area(SxCalls *c, uint32_t area, const uint8_t *text, size_t length)
{
    const uint32_t old = sx_calls_get(c, area, SX_WIN_PROP_TEXT_LENGTH);
    if (replace(c, area, 0, old, NULL, 0) != SX_WIN_OK)
    {
        return -1;
    }
    for (size_t at = 0; at < length;)
    {
        const size_t n = SDL_min(length - at, (size_t)SX_WIN_TEXT_MAX);
        if (replace(c, area, (uint32_t)at, (uint32_t)at, &text[at], n) != SX_WIN_OK)
        {
            return -1;
        }
        at += n;
    }
    return 0;
}

int sx_calls_picture(SxCalls *c, uint32_t picture, const uint8_t *pixels, size_t length)
{
    if (length > SX_WIN_TEXT_MAX)
    {
        return SX_WIN_BAD_SIZE;
    }
    start(c, SX_WIN_SET_PICTURE, SX_WB_PICTURE_SIZE);
    put32(c, SX_WB_PICTURE_ELEMENT, picture);
    sx_win_put16(&c->memory[SX_WB_PICTURE_FORMAT], SX_WIN_PICTURE_RGBA);
    put32(c, SX_WB_PICTURE_ADDRESS, SX_CALLS_TEXT_AT);
    put32(c, SX_WB_PICTURE_LENGTH, (uint32_t)length);
    memcpy(&c->memory[SX_CALLS_TEXT_AT], pixels, length);
    return call(c);
}

int sx_calls_read_area(SxCalls *c, uint32_t area, uint8_t **text, size_t *length)
{
    const size_t want = sx_calls_get(c, area, SX_WIN_PROP_TEXT_LENGTH);
    uint8_t *out = SDL_malloc(want + 1);
    size_t have = 0;
    while (out != NULL && have < want)
    {
        start(c, SX_WIN_READ_TEXT, SX_WB_READ_SIZE);
        put32(c, SX_WB_READ_HANDLE, area);
        put32(c, SX_WB_READ_START, (uint32_t)have);
        put32(c, SX_WB_READ_TO, SX_CALLS_TEXT_AT);
        sx_win_put16(&c->memory[SX_WB_READ_WANTED],
                     (uint16_t)SDL_min(want - have, (size_t)SX_WIN_TEXT_MAX));
        const int st = call(c);
        const size_t n = (st == SX_WIN_OK) ? sx_win_get16(&c->memory[SX_WB_READ_LEN]) : 0;
        if (n == 0)
        {
            SDL_free(out);
            return -1;
        }
        memcpy(&out[have], &c->memory[SX_CALLS_TEXT_AT], n);
        have += n;
    }
    *text = out;
    *length = have;
    return (out != NULL) ? 0 : -1;
}

void sx_calls_add_row(SxCalls *c, uint32_t list, const char *text)
{
    const uint32_t rows = sx_calls_get(c, list, SX_WIN_PROP_ROWS);
    start(c, SX_WIN_INSERT_ROW, SX_WB_ROW_SIZE);
    put32(c, SX_WB_ROW_HANDLE, list);
    put32(c, SX_WB_ROW_ROW, rows);
    put_text(c, SX_WB_ROW_TEXT, text);
    (void)call(c); /* the callers keep within SX_WIN_ROWS_MAX */
}

void sx_calls_clear_rows(SxCalls *c, uint32_t list)
{
    const uint32_t rows = sx_calls_get(c, list, SX_WIN_PROP_ROWS);
    start(c, SX_WIN_REMOVE_ROWS, SX_WB_REMOVE_SIZE);
    put32(c, SX_WB_REMOVE_HANDLE, list);
    put32(c, SX_WB_REMOVE_COUNT, rows);
    (void)call(c); /* no rows: nothing to take out */
}

void sx_calls_timer(SxCalls *c, uint32_t ms)
{
    start(c, SX_WIN_SET_TIMER, SX_WB_TIMER_SIZE);
    put32(c, SX_WB_TIMER_MS, ms);
    sx_win_put16(&c->memory[SX_WB_TIMER_FLAGS], SX_WIN_TIMER_REPEAT);
    (void)call(c); /* without it the status line follows only text changes */
}

bool sx_calls_wait(SxCalls *c, SxCallsEvent *out)
{
    start(c, SX_WIN_WAIT_EVENT, SX_WB_WAIT_SIZE);
    put32(c, SX_WB_WAIT_TIMEOUT, UINT32_MAX); /* -1 */
    if (call(c) != SX_WIN_OK)
    {
        return false;
    }
    const uint8_t *ev = &c->memory[SX_WB_WAIT_EVENT];
    out->kind = sx_win_get16(ev + SX_WE_KIND);
    out->window = sx_win_get32(ev + SX_WE_WINDOW);
    out->element = sx_win_get32(ev + SX_WE_ELEMENT);
    out->x = sx_win_get16(ev + SX_WE_X);
    out->y = sx_win_get16(ev + SX_WE_Y);
    out->key = sx_win_get16(ev + SX_WE_KEY);
    out->character = sx_win_get16(ev + SX_WE_CHARACTER);
    out->value = sx_win_get32(ev + SX_WE_VALUE);
    return true;
}

/* ---- layout ---- */

int sx_calls_button_w(const char *text)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)sx_ui_chars(text) * sx_ui_char_w(t)) + (2 * t->pad);
}

int sx_calls_label_w(const char *text)
{
    return (int)sx_ui_chars(text) * sx_ui_char_w(sx_ui_default_theme());
}

int sx_calls_list_w(size_t chars)
{
    const SxTheme *t = sx_ui_default_theme();
    return ((int)chars * sx_ui_char_w(t)) + (2 * t->pad) + 2; /* + the frame */
}

int sx_calls_row_h(void)
{
    return sx_ui_row_h(sx_ui_default_theme());
}

int sx_calls_wrap_rows(const char *text, int width)
{
    const int cols = width / sx_ui_char_w(sx_ui_default_theme());
    uint8_t cells[SX_WIN_TEXT_MAX]; /* as the window gets it (put_text) */
    const size_t n = sx_ui_from_utf8(cells, sizeof cells, text);
    const size_t rows = sx_ui_wrap(cells, n, (cols > 1) ? (size_t)cols : 1, NULL, NULL, 0);
    return (rows > 0) ? (int)rows : 1;
}

void sx_calls_columns(char *out, size_t n, const int *widths, const char *const *cells,
                      size_t count)
{
    size_t used = 0;
    if (out == NULL || n == 0)
    {
        return;
    }
    out[0] = '\0';
    for (size_t i = 0; i < count && used < n; i++)
    {
        const bool last = (i + 1 == count);
        /* Padded by characters, not bytes: a UTF-8 cell is one character (sx_ui_chars). */
        const size_t chars = sx_ui_chars(cells[i]);
        const int pad = (!last && widths[i] > (int)chars) ? widths[i] - (int)chars : 0;
        const int w = snprintf(out + used, n - used, "%s%s%*s", (i > 0) ? " " : "", cells[i],
                               pad, "");
        used = (w > 0) ? used + (size_t)w : used;
    }
}
