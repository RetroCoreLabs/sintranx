/*
 * raster.c - the drawing core (see raster.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "raster.h"

#include <stdbool.h>
#include <string.h>

static int32_t lower(int32_t a, int32_t b)
{
    return (a < b) ? a : b;
}

static int32_t higher(int32_t a, int32_t b)
{
    return (a > b) ? a : b;
}

void sx_raster_clip(SxRaster *r, SxRasterPoint a, SxRasterPoint b)
{
    r->clip_from.x = higher(lower(a.x, b.x), 0);
    r->clip_from.y = higher(lower(a.y, b.y), 0);
    r->clip_to.x = lower(higher(a.x, b.x), r->w - 1);
    r->clip_to.y = lower(higher(a.y, b.y), r->h - 1);
}

void sx_raster_mark(SxRaster *r, SxRasterPoint a, SxRasterPoint b)
{
    if (!r->changed)
    {
        r->changed = true;
        r->changed_from = a;
        r->changed_to = b;
        return;
    }
    r->changed_from.x = lower(r->changed_from.x, a.x);
    r->changed_from.y = lower(r->changed_from.y, a.y);
    r->changed_to.x = higher(r->changed_to.x, b.x);
    r->changed_to.y = higher(r->changed_to.y, b.y);
}

void sx_raster_mark_all(SxRaster *r)
{
    if (r->w > 0 && r->h > 0)
    {
        sx_raster_mark(r, (SxRasterPoint){0, 0}, (SxRasterPoint){r->w - 1, r->h - 1});
    }
}

bool sx_raster_take_changed(SxRaster *r, SxRasterPoint *from, SxRasterPoint *to)
{
    if (!r->changed)
    {
        return false;
    }
    *from = r->changed_from;
    *to = r->changed_to;
    r->changed = false;
    return true;
}

void sx_raster_clip_none(SxRaster *r)
{
    sx_raster_clip(r, (SxRasterPoint){0, 0}, (SxRasterPoint){r->w - 1, r->h - 1});
}

/* Draw one pixel if it may be drawn. */
static void put(SxRaster *r, int64_t x, int64_t y, uint32_t colour)
{
    if (x >= r->clip_from.x && x <= r->clip_to.x && y >= r->clip_from.y && y <= r->clip_to.y)
    {
        r->pixels[(size_t)y * (size_t)r->w + (size_t)x] = colour;
        const SxRasterPoint at = {(int32_t)x, (int32_t)y};
        sx_raster_mark(r, at, at);
    }
}

void sx_raster_line(SxRaster *r, SxRasterPoint a, SxRasterPoint b, uint16_t mask, unsigned *phase,
                    uint32_t colour)
{
    if (a.x > b.x || (a.x == b.x && a.y > b.y))
    {
        const SxRasterPoint swap = a;
        a = b;
        b = swap;
    }
    const int64_t dx = (int64_t)b.x - a.x;
    const int64_t dy = (int64_t)b.y - a.y;
    const int64_t high = (dy < 0) ? -dy : dy;
    const int64_t down = (dy < 0) ? -1 : 1;
    const bool steep = high > dx;
    const int64_t steps = steep ? high : dx;
    /* the steps that can be inside: those along the line's own direction */
    int64_t from = steep ? ((down > 0) ? (int64_t)r->clip_from.y - a.y : (int64_t)a.y - r->clip_to.y)
                         : (int64_t)r->clip_from.x - a.x;
    int64_t to = steep ? ((down > 0) ? (int64_t)r->clip_to.y - a.y : (int64_t)a.y - r->clip_from.y)
                       : (int64_t)r->clip_to.x - a.x;
    from = (from > 0) ? from : 0;
    to = (to < steps) ? to : steps;
    for (int64_t i = from; i <= to; i++)
    {
        if (((mask >> ((*phase + (uint64_t)i) % 16u)) & 1u) == 0)
        {
            continue;
        }
        const int64_t k = (steps == 0) ? 0 : ((2 * (steep ? dx : high) * i) + steps) / (2 * steps);
        put(r, a.x + (steep ? k : i), a.y + (down * (steep ? i : k)), colour);
    }
    *phase = (unsigned)((*phase + (uint64_t)steps + 1u) % 16u);
}

void sx_raster_outline(SxRaster *r, const SxRasterPoint *p, size_t n, uint32_t colour)
{
    for (size_t i = 0; i < n; i++)
    {
        unsigned phase = 0;
        sx_raster_line(r, p[i], p[(i + 1 < n) ? i + 1 : 0], SX_RASTER_SOLID, &phase, colour);
    }
}

/* The first column at or right of where an edge crosses row y. */
static int64_t crossing(SxRasterPoint a, SxRasterPoint b, int32_t y)
{
    const SxRasterPoint top = (a.y < b.y) ? a : b;
    const SxRasterPoint bottom = (a.y < b.y) ? b : a;
    const int64_t over = ((int64_t)y - top.y) * ((int64_t)bottom.x - top.x);
    const int64_t under = (int64_t)bottom.y - top.y;
    const int64_t whole = over / under; /* towards zero, so already upwards below zero */
    return top.x + whole + ((over % under > 0) ? 1 : 0);
}

/* Flip the inside from each crossing of row y on; an edge has its upper end's row and not its
 * lower end's, so a corner is counted once. */
static void cross_row(const SxRaster *r, const SxRasterPoint *p, size_t n, int32_t y,
                      uint8_t *flip)
{
    for (size_t i = 0; i < n; i++)
    {
        const SxRasterPoint a = p[i];
        const SxRasterPoint b = p[(i + 1 < n) ? i + 1 : 0];
        if (a.y == b.y || y < lower(a.y, b.y) || y >= higher(a.y, b.y))
        {
            continue;
        }
        const int64_t x = crossing(a, b, y);
        if (x <= r->clip_to.x)
        {
            flip[(x > r->clip_from.x) ? x - r->clip_from.x : 0] ^= 1u;
        }
    }
}

void sx_raster_polygon(SxRaster *r, const SxRasterPoint *p, size_t n, uint32_t colour)
{
    uint8_t flip[SX_RASTER_MAX];
    if (n == 0 || r->clip_from.x > r->clip_to.x)
    {
        return;
    }
    int32_t top = p[0].y;
    int32_t bottom = p[0].y;
    for (size_t i = 1; i < n; i++)
    {
        top = lower(top, p[i].y);
        bottom = higher(bottom, p[i].y);
    }
    const size_t across = (size_t)(r->clip_to.x - r->clip_from.x) + 1u;
    for (int32_t y = higher(top, r->clip_from.y); y <= lower(bottom, r->clip_to.y); y++)
    {
        memset(flip, 0, across);
        cross_row(r, p, n, y, flip);
        uint8_t inside = 0;
        uint32_t *row = &r->pixels[(size_t)y * (size_t)r->w + (size_t)r->clip_from.x];
        size_t first = across; /* the first and last pixel filled in this row */
        size_t last = 0;
        for (size_t x = 0; x < across; x++)
        {
            inside ^= flip[x];
            if (inside != 0)
            {
                row[x] = colour;
                first = (first == across) ? x : first;
                last = x;
            }
        }
        if (first < across)
        {
            sx_raster_mark(r, (SxRasterPoint){r->clip_from.x + (int32_t)first, y},
                           (SxRasterPoint){r->clip_from.x + (int32_t)last, y});
        }
    }
    sx_raster_outline(r, p, n, colour);
}

/* One character's pixels. */
static void glyph(SxRaster *r, int64_t left, int64_t top, const uint8_t *rows, int scale,
                  uint32_t colour)
{
    for (int y = 0; y < 8 * scale; y++)
    {
        for (int x = 0; x < 8 * scale; x++)
        {
            if (((rows[y / scale] >> (7 - (x / scale))) & 1u) != 0)
            {
                put(r, left + x, top + y, colour);
            }
        }
    }
}

void sx_raster_text(SxRaster *r, SxRasterPoint at, const SxRasterFont *font, int scale,
                    const uint8_t *text, size_t n, uint32_t colour)
{
    const int cell = 8 * scale;
    if (at.y > r->clip_to.y || (int64_t)at.y + cell <= r->clip_from.y)
    {
        return;
    }
    for (size_t i = 0; i < n; i++)
    {
        const int64_t left = at.x + ((int64_t)i * cell);
        if (left > r->clip_to.x)
        {
            return;
        }
        if (left + cell > r->clip_from.x)
        {
            glyph(r, left, at.y, font->rows[text[i]], scale, colour);
        }
    }
}
