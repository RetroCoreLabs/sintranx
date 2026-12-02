/*
 * gfx_block.c - the graphics library's request blocks (see gfx.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "gfx.h"

#include <string.h>

/* Every byte of the block zero, then the header. */
static int block_begin(SxGfxBlock b, int function, uint32_t size)
{
    if (b.bytes == NULL || b.room < size)
    {
        return SX_GFX_TOO_SMALL;
    }
    memset(b.bytes, 0, size);
    sx_win_put16(b.bytes + SX_WB_FUNCTION, (uint16_t)function);
    sx_win_put16(b.bytes + SX_WB_VERSION, SX_WIN_VERSION);
    sx_win_put32(b.bytes + SX_WB_SIZE, size);
    return 0;
}

static int block_put16(SxGfxBlock b, int st, size_t at, int32_t v)
{
    if (st == 0 && (v < INT16_MIN || v > UINT16_MAX))
    {
        return SX_GFX_TOO_BIG;
    }
    if (st == 0)
    {
        sx_win_put16(b.bytes + at, (uint16_t)((uint32_t)v & 0xFFFFu));
    }
    return st;
}

static int block_put32(SxGfxBlock b, int st, size_t at, uint32_t v)
{
    if (st == 0)
    {
        sx_win_put32(b.bytes + at, v);
    }
    return st;
}

static int block_end(SxGfxBlock b, int st)
{
    if (st == SX_GFX_TOO_BIG)
    {
        sx_win_put16(b.bytes + SX_WB_VERSION, 0);
    }
    return st;
}

int sx_gfx_query(SxGfxBlock b)
{
    int st = block_begin(b, SX_WIN_QUERY, 40);
    return block_end(b, st);
}

int sx_gfx_hello(SxGfxBlock b, int32_t version)
{
    int st = block_begin(b, SX_WIN_HELLO, 20);
    st = block_put16(b, st, 16, version);
    return block_end(b, st);
}

int sx_gfx_open_window(SxGfxBlock b, int32_t width, int32_t height, int32_t flags, SxGfxText title)
{
    int st = block_begin(b, SX_WIN_OPEN_WINDOW, 36);
    st = block_put16(b, st, 16, width);
    st = block_put16(b, st, 18, height);
    st = block_put16(b, st, 20, flags);
    st = block_put32(b, st, 24, title.address);
    st = block_put16(b, st, 28, title.length);
    return block_end(b, st);
}

int sx_gfx_close_window(SxGfxBlock b, uint32_t window)
{
    int st = block_begin(b, SX_WIN_CLOSE_WINDOW, 20);
    st = block_put32(b, st, 16, window);
    return block_end(b, st);
}

int sx_gfx_set_title(SxGfxBlock b, uint32_t window, SxGfxText text)
{
    int st = block_begin(b, SX_WIN_SET_TITLE, 28);
    st = block_put32(b, st, 16, window);
    st = block_put32(b, st, 20, text.address);
    st = block_put16(b, st, 24, text.length);
    return block_end(b, st);
}

int sx_gfx_move_resize(SxGfxBlock b, uint32_t window, int32_t x, int32_t y, int32_t width,
                       int32_t height)
{
    int st = block_begin(b, SX_WIN_MOVE_RESIZE, 28);
    st = block_put32(b, st, 16, window);
    st = block_put16(b, st, 20, x);
    st = block_put16(b, st, 22, y);
    st = block_put16(b, st, 24, width);
    st = block_put16(b, st, 26, height);
    return block_end(b, st);
}

int sx_gfx_show_hide(SxGfxBlock b, uint32_t window, int32_t shown)
{
    int st = block_begin(b, SX_WIN_SHOW_HIDE, 24);
    st = block_put32(b, st, 16, window);
    st = block_put16(b, st, 20, shown);
    return block_end(b, st);
}

int sx_gfx_create_element(SxGfxBlock b, const SxGfxElement *e)
{
    int st = block_begin(b, SX_WIN_CREATE_ELEMENT, 44);
    st = block_put16(b, st, 16, e->kind);
    st = block_put32(b, st, 20, e->parent);
    st = block_put16(b, st, 24, e->x);
    st = block_put16(b, st, 26, e->y);
    st = block_put16(b, st, 28, e->width);
    st = block_put16(b, st, 30, e->height);
    st = block_put32(b, st, 32, e->text.address);
    st = block_put16(b, st, 36, e->text.length);
    return block_end(b, st);
}

int sx_gfx_destroy_element(SxGfxBlock b, uint32_t element)
{
    int st = block_begin(b, SX_WIN_DESTROY_ELEMENT, 20);
    st = block_put32(b, st, 16, element);
    return block_end(b, st);
}

int sx_gfx_set_property(SxGfxBlock b, uint32_t element, int32_t number, uint32_t value)
{
    int st = block_begin(b, SX_WIN_SET_PROPERTY, 28);
    st = block_put32(b, st, 16, element);
    st = block_put16(b, st, 20, number);
    st = block_put32(b, st, 24, value);
    return block_end(b, st);
}

int sx_gfx_get_property(SxGfxBlock b, uint32_t element, int32_t number)
{
    int st = block_begin(b, SX_WIN_GET_PROPERTY, 28);
    st = block_put32(b, st, 16, element);
    st = block_put16(b, st, 20, number);
    return block_end(b, st);
}

int sx_gfx_set_text(SxGfxBlock b, uint32_t element, SxGfxText text)
{
    int st = block_begin(b, SX_WIN_SET_TEXT, 28);
    st = block_put32(b, st, 16, element);
    st = block_put32(b, st, 20, text.address);
    st = block_put16(b, st, 24, text.length);
    return block_end(b, st);
}

int sx_gfx_get_text(SxGfxBlock b, uint32_t element, uint32_t address, int32_t room)
{
    int st = block_begin(b, SX_WIN_GET_TEXT, 28);
    st = block_put32(b, st, 16, element);
    st = block_put32(b, st, 20, address);
    st = block_put16(b, st, 24, room);
    return block_end(b, st);
}

int sx_gfx_replace_text(SxGfxBlock b, uint32_t element, uint32_t start, uint32_t end,
                        SxGfxText text)
{
    int st = block_begin(b, SX_WIN_REPLACE_TEXT, 36);
    st = block_put32(b, st, 16, element);
    st = block_put32(b, st, 20, start);
    st = block_put32(b, st, 24, end);
    st = block_put32(b, st, 28, text.address);
    st = block_put16(b, st, 32, text.length);
    return block_end(b, st);
}

int sx_gfx_read_text(SxGfxBlock b, uint32_t element, uint32_t start, uint32_t address,
                     int32_t wanted)
{
    int st = block_begin(b, SX_WIN_READ_TEXT, 32);
    st = block_put32(b, st, 16, element);
    st = block_put32(b, st, 20, start);
    st = block_put32(b, st, 24, address);
    st = block_put16(b, st, 28, wanted);
    return block_end(b, st);
}

int sx_gfx_insert_row(SxGfxBlock b, uint32_t list, uint32_t row, SxGfxText text)
{
    int st = block_begin(b, SX_WIN_INSERT_ROW, 32);
    st = block_put32(b, st, 16, list);
    st = block_put32(b, st, 20, row);
    st = block_put32(b, st, 24, text.address);
    st = block_put16(b, st, 28, text.length);
    return block_end(b, st);
}

int sx_gfx_remove_rows(SxGfxBlock b, uint32_t list, uint32_t row, uint32_t count)
{
    int st = block_begin(b, SX_WIN_REMOVE_ROWS, 28);
    st = block_put32(b, st, 16, list);
    st = block_put32(b, st, 20, row);
    st = block_put32(b, st, 24, count);
    return block_end(b, st);
}

int sx_gfx_edit_text(SxGfxBlock b, uint32_t element, int32_t edit)
{
    int st = block_begin(b, SX_WIN_EDIT_TEXT, 24);
    st = block_put32(b, st, 16, element);
    st = block_put16(b, st, 20, edit);
    return block_end(b, st);
}

int sx_gfx_wait_event(SxGfxBlock b, uint32_t ms, uint32_t mask)
{
    int st = block_begin(b, SX_WIN_WAIT_EVENT, 56);
    st = block_put32(b, st, 16, ms);
    st = block_put32(b, st, 20, mask);
    return block_end(b, st);
}

int sx_gfx_set_timer(SxGfxBlock b, uint32_t ms, int32_t flags)
{
    int st = block_begin(b, SX_WIN_SET_TIMER, 28);
    st = block_put32(b, st, 16, ms);
    st = block_put16(b, st, 20, flags);
    return block_end(b, st);
}

int sx_gfx_cancel_timer(SxGfxBlock b, uint32_t timer)
{
    int st = block_begin(b, SX_WIN_CANCEL_TIMER, 20);
    st = block_put32(b, st, 16, timer);
    return block_end(b, st);
}

int sx_gfx_flush_events(SxGfxBlock b, uint32_t mask)
{
    int st = block_begin(b, SX_WIN_FLUSH_EVENTS, 20);
    st = block_put32(b, st, 16, mask);
    return block_end(b, st);
}

int sx_gfx_submit_batch(SxGfxBlock b, uint32_t area, uint32_t address, uint32_t length)
{
    int st = block_begin(b, SX_GFX_SUBMIT_BATCH, 28);
    st = block_put32(b, st, 16, area);
    st = block_put32(b, st, 20, address);
    st = block_put32(b, st, 24, length);
    return block_end(b, st);
}
