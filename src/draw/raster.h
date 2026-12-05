/*
 * raster.h - the drawing core: lines, polygons and text in integer device pixels with clipping.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Plain C, integers only, no SDL. Used by the window call's drawing areas (win/drawing.h); the
 * Tektronix plane takes it too (src/docs/plan-tektronix.md step 3). Coordinates may be far
 * outside the picture: a shape costs no more than the pixels of the picture it can reach.
 */
#ifndef RASTER_H
#define RASTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SX_RASTER_MAX   2048       /* the largest width and height */
#define SX_RASTER_FAR   0x10000000 /* a coordinate's largest size; what is further is undefined */
#define SX_RASTER_SOLID 0xFFFFu

/** A point in device pixels; y grows downwards. */
typedef struct
{
    int32_t x;
    int32_t y;
} SxRasterPoint;

/** A picture: w times h pixels, row by row, and the corners of what may be drawn (included).
 *  changed: pixels were written since the user last took the changed rectangle; changed_from
 *  and changed_to are then its corners (included). A zeroed raster has no change. */
typedef struct
{
    uint32_t *pixels;
    int w;
    int h;
    SxRasterPoint clip_from;
    SxRasterPoint clip_to;
    bool changed;
    SxRasterPoint changed_from;
    SxRasterPoint changed_to;
} SxRaster;

/** An 8 x 8 font: 256 characters of 8 rows, the leftmost pixel the highest bit. */
typedef struct
{
    uint8_t rows[256][8];
} SxRasterFont;

/**
 * @brief Set what may be drawn: the part of a rectangle that is in the picture.
 * @param a One corner.
 * @param b The opposite corner; both are included.
 */
void sx_raster_clip(SxRaster *r, SxRasterPoint a, SxRasterPoint b);

/** @brief Count the rectangle a..b (corners included, inside the picture) as changed. */
void sx_raster_mark(SxRaster *r, SxRasterPoint a, SxRasterPoint b);

/** @brief Count the whole picture as changed. */
void sx_raster_mark_all(SxRaster *r);

/**
 * @brief Take the changed rectangle and start counting again.
 * @param from Gets its top left corner.
 * @param to Gets its bottom right corner (included).
 * @return false: nothing changed since the last take (from and to are not written).
 */
bool sx_raster_take_changed(SxRaster *r, SxRasterPoint *from, SxRasterPoint *to);

/** @brief Let the whole picture be drawn. */
void sx_raster_clip_none(SxRaster *r);

/**
 * @brief A line, both ends included, the same pixels from either end: RetroTerm's walk
 *        (InMemoryGraphicsSurface.DrawLine) as a formula. The pixel nearest the line in each
 *        column (row, when steep), a tie to the side of the later end.
 * @param mask The pattern, bit 0 first; a set bit draws its pixel.
 * @param phase Where in the pattern the line starts; left where the next line goes on. The
 *        pattern runs from the line's left end (upright: from the top).
 */
void sx_raster_line(SxRaster *r, SxRasterPoint a, SxRasterPoint b, uint16_t mask, unsigned *phase,
                    uint32_t colour);

/**
 * @brief Fill a polygon, even-odd, its outline included. One point: that pixel.
 * @param p The points; the last is joined to the first.
 */
void sx_raster_polygon(SxRaster *r, const SxRasterPoint *p, size_t n, uint32_t colour);

/** @brief The outline of a polygon, solid. */
void sx_raster_outline(SxRaster *r, const SxRasterPoint *p, size_t n, uint32_t colour);

/**
 * @brief Characters in a row; only their set pixels are drawn.
 * @param at The top left pixel of the first character's cell.
 * @param scale Each font pixel is this many pixels square.
 */
void sx_raster_text(SxRaster *r, SxRasterPoint at, const SxRasterFont *font, int scale,
                    const uint8_t *text, size_t n, uint32_t colour);

#endif /* RASTER_H */
