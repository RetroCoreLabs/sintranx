/*
 * gfx_draw.c - the graphics library's fixed point and drawing batch (see gfx.h).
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

/* ---- float to fixed point ---- */

/* v to the form's fixed point. The scaling is by a power of two and v - trunc(v) is exact, so
 * the rounding sees the value itself; adding 0.5 first would round twice. */
static int fix(double v, int form, int32_t *out)
{
    const double low = (form == SX_GFX_FORM_16) ? -32768.0 : -2147483648.0;
    const double s = v * ((form == SX_GFX_FORM_16) ? 16384.0 : 65536.0);
    if (!(s >= low && s < -low))
    {
        return SX_GFX_TOO_BIG; /* also what is no number */
    }
    int64_t t = (int64_t)s; /* truncates */
    const double f = s - (double)t;
    if (f >= 0.5)
    {
        t++;
    }
    else if (f < -0.5)
    {
        t--;
    }
    if (t > (int64_t)-low - 1)
    {
        return SX_GFX_TOO_BIG;
    }
    *out = (int32_t)t;
    return 0;
}

int sx_gfx_fix16(double v, int16_t *out)
{
    int32_t t = 0;
    const int st = fix(v, SX_GFX_FORM_16, &t);
    if (st == 0)
    {
        *out = (int16_t)t;
    }
    return st;
}

int sx_gfx_fix32(double v, int32_t *out)
{
    return fix(v, SX_GFX_FORM_32, out);
}

/* ---- the drawing batch ---- */

static size_t stream_room(const SxGfxBatch *b)
{
    const size_t n = b->room - SX_GFX_STREAM_AT;
    return (n > SX_GFX_STREAM_MAX) ? SX_GFX_STREAM_MAX : n;
}

static int batch_form(const SxGfxBatch *b)
{
    return sx_win_get16(b->bytes + SX_GFX_STREAM_AT + 4);
}

int sx_gfx_batch_begin(SxGfxBatch *b, uint32_t area, int space, int form)
{
    if (space < SX_GFX_SPACE_PIXELS || space > SX_GFX_SPACE_NDC || form < SX_GFX_FORM_16 ||
        form > SX_GFX_FORM_32)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    if (b->bytes == NULL || b->room < SX_GFX_STREAM_AT + 12u) /* the header and one CLEAR */
    {
        return SX_GFX_TOO_SMALL;
    }
    memset(b->bytes, 0, SX_GFX_STREAM_AT + 8u);
    uint8_t *stream = b->bytes + SX_GFX_STREAM_AT;
    sx_win_put16(stream, 1);
    sx_win_put16(stream + 2, (uint16_t)space);
    sx_win_put16(stream + 4, (uint16_t)form);
    b->area = area;
    b->used = 8;
    return 0;
}

int sx_gfx_batch_send(SxGfxBatch *b)
{
    if (b->used == 0)
    {
        return SX_GFX_NOT_OPEN;
    }
    if (b->used == 8)
    {
        return 0;
    }
    const SxGfxBlock block = {b->bytes, SX_GFX_STREAM_AT};
    int st = sx_gfx_submit_batch(block, b->area, b->address + SX_GFX_STREAM_AT, (uint32_t)b->used);
    if (st == 0)
    {
        st = b->call(b->context, b->address);
    }
    if (st == 0)
    {
        b->used = 8;
    }
    return st;
}

/* Room for a record of n bytes; the batch is sent when it is full. */
static int batch_space(SxGfxBatch *b, size_t n)
{
    if (b->used == 0)
    {
        return SX_GFX_NOT_OPEN;
    }
    if (n > stream_room(b) - 8)
    {
        return SX_GFX_TOO_LONG;
    }
    return (n > stream_room(b) - b->used) ? sx_gfx_batch_send(b) : 0;
}

/* Put a record's opcode and length, its other bytes zero; where its first field goes. */
static uint8_t *batch_record(SxGfxBatch *b, int op, size_t n)
{
    uint8_t *at = b->bytes + SX_GFX_STREAM_AT + b->used;
    memset(at, 0, n);
    sx_win_put16(at, (uint16_t)op);
    sx_win_put16(at + 2, (uint16_t)n);
    b->used += n;
    return at + 4;
}

/* A point already seen to fit, in the batch's form; where the next one goes. */
static uint8_t *put_point(const SxGfxBatch *b, uint8_t *at, SxGfxPoint p)
{
    const double v[2] = {p.x, p.y};
    for (int i = 0; i < 2; i++)
    {
        int32_t t = 0;
        (void)fix(v[i], batch_form(b), &t); /* point_fits said so */
        if (batch_form(b) == SX_GFX_FORM_16)
        {
            sx_win_put16(at, (uint16_t)((uint32_t)t & 0xFFFFu));
            at += 2;
        }
        else
        {
            sx_win_put32(at, (uint32_t)t);
            at += 4;
        }
    }
    return at;
}

static bool point_fits(const SxGfxBatch *b, SxGfxPoint p)
{
    int32_t t = 0;
    return fix(p.x, batch_form(b), &t) == 0 && fix(p.y, batch_form(b), &t) == 0;
}

/* Bytes of a point. */
static size_t point_size(const SxGfxBatch *b)
{
    return (batch_form(b) == SX_GFX_FORM_16) ? 4 : 8;
}

/* A record of n points; counted: a count field before them. */
static int put_points(SxGfxBatch *b, int op, int n, const SxGfxPoint *p, bool counted)
{
    if (b->used == 0)
    {
        return SX_GFX_NOT_OPEN;
    }
    if (n < 1 || n > INT16_MAX) /* the count an ND-100 INTEGER holds */
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    for (int i = 0; i < n; i++)
    {
        if (!point_fits(b, p[i]))
        {
            return SX_GFX_TOO_BIG;
        }
    }
    const size_t size = (counted ? 8u : 4u) + (size_t)n * point_size(b);
    const int st = batch_space(b, size);
    if (st != 0)
    {
        return st;
    }
    uint8_t *at = batch_record(b, op, size);
    if (counted)
    {
        sx_win_put16(at, (uint16_t)n);
        at += 4;
    }
    for (int i = 0; i < n; i++)
    {
        at = put_point(b, at, p[i]);
    }
    return 0;
}

int sx_gfx_move(SxGfxBatch *b, double x, double y)
{
    const SxGfxPoint p = {x, y};
    return put_points(b, 1, 1, &p, false);
}

int sx_gfx_line(SxGfxBatch *b, double x, double y)
{
    const SxGfxPoint p = {x, y};
    return put_points(b, 2, 1, &p, false);
}

int sx_gfx_polyline(SxGfxBatch *b, int n, const SxGfxPoint *p)
{
    return put_points(b, 3, n, p, true);
}

int sx_gfx_polymarker(SxGfxBatch *b, int n, const SxGfxPoint *p)
{
    return put_points(b, 4, n, p, true);
}

int sx_gfx_fill_area(SxGfxBatch *b, int n, const SxGfxPoint *p)
{
    return put_points(b, 5, n, p, true);
}

int sx_gfx_text(SxGfxBatch *b, SxGfxPoint at, const uint8_t *text, size_t length)
{
    if (b->used == 0)
    {
        return SX_GFX_NOT_OPEN;
    }
    if (length < 1 || length > INT16_MAX)
    {
        return SX_WIN_BAD_ARGUMENT;
    }
    if (!point_fits(b, at))
    {
        return SX_GFX_TOO_BIG;
    }
    const size_t size = 8 + point_size(b) + (length + 3) / 4 * 4;
    const int st = batch_space(b, size);
    if (st != 0)
    {
        return st;
    }
    uint8_t *to = put_point(b, batch_record(b, 6, size), at);
    sx_win_put16(to, (uint16_t)length);
    memcpy(to + 4, text, length);
    return 0;
}

int sx_gfx_colour(SxGfxBatch *b, uint32_t colour)
{
    const int st = batch_space(b, 8);
    if (st == 0)
    {
        sx_win_put32(batch_record(b, 7, 8), colour);
    }
    return st;
}

static int put_style(SxGfxBatch *b, int op, int32_t style)
{
    if (style < INT16_MIN || style > UINT16_MAX)
    {
        return SX_GFX_TOO_BIG;
    }
    const int st = batch_space(b, 8);
    if (st == 0)
    {
        sx_win_put16(batch_record(b, op, 8), (uint16_t)((uint32_t)style & 0xFFFFu));
    }
    return st;
}

int sx_gfx_line_style(SxGfxBatch *b, int32_t style)
{
    return put_style(b, 8, style);
}

int sx_gfx_fill_style(SxGfxBatch *b, int32_t style)
{
    return put_style(b, 9, style);
}

int sx_gfx_clip(SxGfxBatch *b, SxGfxPoint from, SxGfxPoint to)
{
    const SxGfxPoint p[2] = {from, to};
    return put_points(b, 10, 2, p, false);
}

int sx_gfx_clear(SxGfxBatch *b)
{
    const int st = batch_space(b, 4);
    if (st == 0)
    {
        (void)batch_record(b, 11, 4); /* no fields */
    }
    return st;
}
