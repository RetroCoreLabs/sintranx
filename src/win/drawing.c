/*
 * drawing.c - a drawing area of the window call (see drawing.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "drawing.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "wincall.h"

#define RECORD_HEADER 4u
#define PIECE_HEADER  8u
#define SPACE_PIXELS  1u
#define SPACE_NDC     2u
#define FORM_16       1u
#define FORM_32       2u
#define MARK          3 /* a marker reaches this many pixels from its point */

/* ---- a record's fields ---- */

static unsigned number_size(uint16_t form)
{
    return (form == FORM_16) ? 2u : 4u;
}

/* A number as 16.16: the 16-bit form has 1.0 = 16384. */
static int32_t number(const uint8_t *p, uint16_t form)
{
    if (form == FORM_16)
    {
        return (int32_t)sx_win_get16s(p) * 4;
    }
    const uint32_t v = sx_win_get32(p);
    return (v <= INT32_MAX) ? (int32_t)v : (int32_t)((int64_t)v - 0x100000000LL);
}

static SxDrawPoint point(const uint8_t *p, uint16_t space, uint16_t form)
{
    const SxDrawPoint at = {space, number(p, form), number(p + number_size(form), form)};
    return at;
}

/* ---- the check ---- */

static int bad(uint16_t *detail, size_t at, int status)
{
    *detail = (uint16_t)at;
    return status;
}

/* The length a record should have, 0 when its count is refused (at the offset *fault). */
static size_t right_length(const uint8_t *r, size_t room, uint16_t form, size_t *fault)
{
    const size_t pair = 2u * number_size(form);
    size_t at = RECORD_HEADER;
    switch (sx_win_get16(r))
    {
    case SX_DRAW_MOVE:
    case SX_DRAW_LINE:
        return at + pair;
    case SX_DRAW_TEXT:
        at += pair;
        SDL_FALLTHROUGH; /* then the count, as a polyline */
    case SX_DRAW_POLYLINE:
    case SX_DRAW_POLYMARKER:
    case SX_DRAW_FILL_AREA:
    {
        if (room < at + 4u)
        {
            return at + 4u;
        }
        const size_t count = sx_win_get16(r + at);
        *fault = at;
        if (count == 0 || count > INT16_MAX)
        {
            return 0;
        }
        return at + 4u + ((at == RECORD_HEADER) ? count * pair : ((count + 3u) / 4u) * 4u);
    }
    case SX_DRAW_COLOUR:
    case SX_DRAW_LINE_STYLE:
    case SX_DRAW_FILL_STYLE:
        return at + 4u;
    case SX_DRAW_CLIP:
        return at + (2u * pair);
    default: /* SX_DRAW_CLEAR; the caller let no other in */
        return at;
    }
}

/* The characters and the filling bytes of a TEXT record. */
static int check_text(const uint8_t *r, size_t length, size_t count_at, size_t *fault)
{
    const size_t first = count_at + 4u;
    const size_t count = sx_win_get16(r + count_at);
    for (size_t i = first; i < length; i++)
    {
        *fault = i;
        if (i >= first + count)
        {
            if (r[i] != 0)
            {
                return SX_WIN_RESERVED_NOT_ZERO;
            }
        }
        else if ((r[i] & 0x7Fu) < 0x20u || r[i] == 0x7Fu)
        {
            return SX_WIN_BAD_ARGUMENT;
        }
    }
    return SX_WIN_OK;
}

/* The fields of a record whose length is right; *fault: the offset in it. */
static int check_fields(const uint8_t *r, size_t length, uint16_t form, size_t *fault)
{
    const uint16_t opcode = sx_win_get16(r);
    size_t reserved = 0;
    int st = SX_WIN_OK;
    *fault = RECORD_HEADER;
    switch (opcode)
    {
    case SX_DRAW_POLYLINE:
    case SX_DRAW_POLYMARKER:
    case SX_DRAW_FILL_AREA:
        reserved = RECORD_HEADER + 2u;
        break;
    case SX_DRAW_TEXT:
        reserved = RECORD_HEADER + (2u * number_size(form)) + 2u;
        st = check_text(r, length, reserved - 2u, fault);
        break;
    case SX_DRAW_COLOUR:
        return sx_win_colour_ok(sx_win_get32(r + RECORD_HEADER)) ? SX_WIN_OK : SX_WIN_BAD_ARGUMENT;
    case SX_DRAW_LINE_STYLE:
    case SX_DRAW_FILL_STYLE:
    {
        const uint16_t style = sx_win_get16(r + RECORD_HEADER);
        const bool line = opcode == SX_DRAW_LINE_STYLE;
        reserved = RECORD_HEADER + 2u;
        if (style > (line ? SX_DRAW_DASH_DOT : SX_DRAW_FILLED) || (line && style == 0))
        {
            return SX_WIN_BAD_ARGUMENT;
        }
        break;
    }
    default:
        break;
    }
    if (reserved != 0 && sx_win_get16(r + reserved) != 0)
    {
        *fault = reserved;
        return SX_WIN_RESERVED_NOT_ZERO;
    }
    return st;
}

static int check_header(const uint8_t *b, uint16_t *detail)
{
    if (sx_win_get16(b) != 1)
    {
        return bad(detail, 0, SX_WIN_BAD_VERSION);
    }
    const uint16_t space = sx_win_get16(b + 2);
    const uint16_t form = sx_win_get16(b + 4);
    if (space != SPACE_PIXELS && space != SPACE_NDC)
    {
        return bad(detail, 2, SX_WIN_BAD_ARGUMENT);
    }
    /* the 16-bit form holds -2 to +2 only: no pixels */
    if (form != FORM_32 && (form != FORM_16 || space == SPACE_PIXELS))
    {
        return bad(detail, 4, SX_WIN_BAD_ARGUMENT);
    }
    return (sx_win_get16(b + 6) == 0) ? SX_WIN_OK : bad(detail, 6, SX_WIN_RESERVED_NOT_ZERO);
}

int sx_drawing_check(const uint8_t *b, size_t n, uint16_t *detail)
{
    const int st = check_header(b, detail);
    if (st != SX_WIN_OK)
    {
        return st;
    }
    const uint16_t form = sx_win_get16(b + 4);
    for (size_t at = SX_BATCH_HEADER; at < n;)
    {
        size_t fault = 0;
        const uint8_t *r = b + at;
        if (n - at < RECORD_HEADER)
        {
            return bad(detail, at, SX_WIN_BAD_ARGUMENT);
        }
        const uint16_t opcode = sx_win_get16(r);
        if (opcode < SX_DRAW_MOVE || opcode > SX_DRAW_CLEAR)
        {
            return bad(detail, at, SX_WIN_BAD_ARGUMENT);
        }
        const size_t length = sx_win_get16(r + 2);
        const size_t right = right_length(r, n - at, form, &fault);
        if (right == 0)
        {
            return bad(detail, at + fault, SX_WIN_BAD_ARGUMENT);
        }
        if (length != right || length > n - at)
        {
            return bad(detail, at + 2u, SX_WIN_BAD_ARGUMENT);
        }
        const int fields = check_fields(r, length, form, &fault);
        if (fields != SX_WIN_OK)
        {
            return bad(detail, at + fault, fields);
        }
        at += length;
    }
    return SX_WIN_OK;
}

/* ---- the state and the store ---- */

/* What a record changes of the state. A pattern begins anew at MOVE, SET-LINE-STYLE and CLEAR;
 * how far a line takes it is added where the line's pixels are known. */
static void step(SxDrawState *s, const uint8_t *r, uint16_t space, uint16_t form)
{
    const uint8_t *fields = r + RECORD_HEADER;
    switch (sx_win_get16(r))
    {
    case SX_DRAW_MOVE:
        s->phase = 0;
        s->at = point(fields, space, form);
        break;
    case SX_DRAW_LINE:
        s->at = point(fields, space, form);
        break;
    case SX_DRAW_COLOUR:
        s->colour = sx_win_get32(fields);
        break;
    case SX_DRAW_LINE_STYLE:
        s->phase = 0;
        s->line = sx_win_get16(fields);
        break;
    case SX_DRAW_FILL_STYLE:
        s->fill = sx_win_get16(fields);
        break;
    case SX_DRAW_CLIP:
        s->clip_from = point(fields, space, form);
        s->clip_to = point(fields + (2u * number_size(form)), space, form);
        break;
    case SX_DRAW_CLEAR:
        s->phase = 0;
        break;
    default:
        break;
    }
}

SxDrawing *sx_drawing_create(void)
{
    SxDrawing *d = SDL_calloc(1, sizeof *d);
    if (d != NULL)
    {
        d->base.at.space = SPACE_PIXELS;
        d->base.line = SX_DRAW_SOLID;
        d->base.fill = SX_DRAW_FILLED;
        d->end = d->base;
    }
    return d;
}

void sx_drawing_destroy(SxDrawing *d)
{
    if (d != NULL)
    {
        SDL_free(d->b);
        SDL_free(d);
    }
}

int sx_drawing_add(SxDrawing *d, const uint8_t *b, size_t n)
{
    const uint16_t space = sx_win_get16(b + 2);
    const uint16_t form = sx_win_get16(b + 4);
    SxDrawState end = d->end;
    SxDrawState base = d->base;
    bool cleared = false;
    size_t from = SX_BATCH_HEADER; /* what is stored of the batch */
    for (size_t at = SX_BATCH_HEADER; at < n; at += sx_win_get16(b + at + 2))
    {
        step(&end, b + at, space, form);
        if (sx_win_get16(b + at) == SX_DRAW_CLEAR)
        {
            cleared = true;
            base = end;
            from = at + RECORD_HEADER;
        }
    }
    const size_t kept = cleared ? 0 : d->len;
    const size_t more = (n > from) ? PIECE_HEADER + (n - from) : 0;
    if (kept + more > SX_DRAWING_MAX)
    {
        return SX_WIN_TOO_MANY;
    }
    if (more > 0)
    {
        uint8_t *grown = SDL_realloc(d->b, SDL_max(kept + more, d->len));
        if (grown == NULL)
        {
            return SX_WIN_TOO_MANY;
        }
        d->b = grown;
        sx_win_put32(grown + kept, (uint32_t)(n - from));
        sx_win_put16(grown + kept + 4, space);
        sx_win_put16(grown + kept + 6, form);
        memcpy(grown + kept + PIECE_HEADER, b + from, n - from);
    }
    d->len = kept + more;
    d->base = base;
    d->end = end;
    d->serial += cleared ? 1u : 0u;
    return SX_WIN_OK;
}

/* ---- playing ---- */

static int32_t nearest(int64_t v)
{
    const int64_t up = v + 32768;
    const int64_t whole = up / 65536;
    const int64_t floor = whole - ((up % 65536 < 0) ? 1 : 0);
    return (int32_t)SDL_clamp(floor, -SX_RASTER_FAR, SX_RASTER_FAR);
}

/* The pixel of a point. NDC: the unit square is the largest square in the lower left of the
 * area, 0 its first pixel and 1 its last, y upwards. */
static SxRasterPoint pixel(const SxRaster *r, SxDrawPoint p)
{
    SxRasterPoint at = {nearest(p.x), nearest(p.y)};
    if (p.space == SPACE_NDC)
    {
        const int64_t last = (int64_t)SDL_min(r->w, r->h) - 1;
        at.x = nearest(p.x * last);
        at.y = r->h - 1 - nearest(p.y * last);
    }
    return at;
}

static void set_clip(SxPlayer *p)
{
    if (p->state.clip_from.space == 0)
    {
        sx_raster_clip_none(&p->raster);
        return;
    }
    sx_raster_clip(&p->raster, pixel(&p->raster, p->state.clip_from),
                   pixel(&p->raster, p->state.clip_to));
}

void sx_player_start(SxPlayer *p, const SxDrawState *base)
{
    p->state = *base;
    p->at = 0;
    p->left = 0;
    memset(p->raster.pixels, 0,
           (size_t)p->raster.w * (size_t)p->raster.h * sizeof p->raster.pixels[0]);
    sx_raster_mark_all(&p->raster); /* every pixel was set to 0 */
}

static uint16_t line_mask(uint16_t style)
{
    switch (style)
    {
    case SX_DRAW_DASHED:
        return 0x0F0Fu; /* four drawn, four not */
    case SX_DRAW_DOTTED:
        return 0x5555u; /* every other */
    case SX_DRAW_DASH_DOT:
        return 0x18FFu; /* eight, gap of three, two, gap of three */
    default:
        return SX_RASTER_SOLID;
    }
}

static uint32_t ink(const SxPlayer *p)
{
    return p->pixel_of((p->state.colour != 0) ? p->state.colour : p->text_colour);
}

/* An asterisk. */
static void marker(SxPlayer *p, SxRasterPoint m)
{
    static const SxRasterPoint ENDS[] = {{MARK, 0}, {0, MARK}, {MARK, MARK}, {MARK, -MARK}};
    for (size_t i = 0; i < sizeof ENDS / sizeof ENDS[0]; i++)
    {
        unsigned phase = 0;
        const SxRasterPoint a = {m.x - ENDS[i].x, m.y - ENDS[i].y};
        const SxRasterPoint b = {m.x + ENDS[i].x, m.y + ENDS[i].y};
        sx_raster_line(&p->raster, a, b, SX_RASTER_SOLID, &phase, ink(p));
    }
}

/* A polyline, polymarker or fill area. What it goes through. */
static uint64_t draw_points(SxPlayer *p, const uint8_t *r)
{
    const size_t n = sx_win_get16(r + RECORD_HEADER);
    const size_t pair = 2u * number_size(p->form);
    const uint64_t across = (uint64_t)SDL_max(p->raster.w, p->raster.h);
    const uint32_t colour = ink(p);
    unsigned phase = 0;
    for (size_t i = 0; i < n; i++)
    {
        p->points[i] = pixel(&p->raster, point(r + RECORD_HEADER + 4u + (i * pair), p->space,
                                               p->form));
    }
    switch (sx_win_get16(r))
    {
    case SX_DRAW_POLYLINE:
        for (size_t i = 0; i + 1 < n || i == 0; i++)
        {
            sx_raster_line(&p->raster, p->points[i], p->points[(n > 1) ? i + 1 : i],
                           line_mask(p->state.line), &phase, colour);
        }
        return n * across;
    case SX_DRAW_POLYMARKER:
        for (size_t i = 0; i < n; i++)
        {
            marker(p, p->points[i]);
        }
        return n * 32u;
    default:
        if (p->state.fill == SX_DRAW_HOLLOW)
        {
            sx_raster_outline(&p->raster, p->points, n, colour);
            return n * across;
        }
        sx_raster_polygon(&p->raster, p->points, n, colour);
        return (n + across) * across;
    }
}

/* One record; what it goes through, about. */
static uint64_t play(SxPlayer *p, const uint8_t *r)
{
    const SxRasterPoint before = pixel(&p->raster, p->state.at);
    const size_t pair = 2u * number_size(p->form);
    step(&p->state, r, p->space, p->form);
    switch (sx_win_get16(r))
    {
    case SX_DRAW_LINE:
        sx_raster_line(&p->raster, before, pixel(&p->raster, p->state.at),
                       line_mask(p->state.line), &p->state.phase, ink(p));
        return (uint64_t)SDL_max(p->raster.w, p->raster.h);
    case SX_DRAW_POLYLINE:
    case SX_DRAW_POLYMARKER:
    case SX_DRAW_FILL_AREA:
        return draw_points(p, r);
    case SX_DRAW_TEXT:
    {
        const uint8_t *count = r + RECORD_HEADER + pair;
        const SxDrawPoint at = point(r + RECORD_HEADER, p->space, p->form);
        sx_raster_text(&p->raster, pixel(&p->raster, at), p->font, p->scale, count + 4,
                       sx_win_get16(count), ink(p));
        return (uint64_t)sx_win_get16(count) * 256u;
    }
    case SX_DRAW_CLIP:
        set_clip(p);
        return 1;
    default:
        return 1;
    }
}

bool sx_player_run(SxPlayer *p, const uint8_t *b, size_t n, uint64_t work)
{
    uint64_t done = 0;
    size_t at = 0;
    set_clip(p);
    while (at < n && done < work)
    {
        if (p->left == 0)
        {
            p->left = sx_win_get32(b + at);
            p->space = sx_win_get16(b + at + 4);
            p->form = sx_win_get16(b + at + 6);
            at += PIECE_HEADER;
            continue;
        }
        const size_t length = sx_win_get16(b + at + 2);
        done += play(p, b + at);
        at += length;
        p->left -= length;
    }
    p->at += at;
    return at > 0;
}
