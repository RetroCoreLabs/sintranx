/*
 * drawing.h - a drawing area of the window call: the check of a batch, the stored drawing and
 * its playing onto a picture (window-call-design.md sections 10 and 19).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The records stay as they were sent: coordinates and colours become pixels only when the
 * drawing is played, so a new size or colour plays it again. The service's lock covers a
 * SxDrawing; a SxPlayer belongs to whoever plays, with bytes copied out of the drawing.
 */
#ifndef DRAWING_H
#define DRAWING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "raster.h"

#define SX_BATCH_MAX     65532   /* bytes in one batch, its header included */
#define SX_BATCH_HEADER  8       /* version, space, form, 0 */
#define SX_DRAWING_MAX   1048576 /* bytes stored for one drawing area */
#define SX_DRAWING_POINTS (SX_BATCH_MAX / 4) /* more than a record can have */

/** The drawing records (design section 10). */
typedef enum
{
    SX_DRAW_MOVE = 1,
    SX_DRAW_LINE = 2,
    SX_DRAW_POLYLINE = 3,
    SX_DRAW_POLYMARKER = 4,
    SX_DRAW_FILL_AREA = 5,
    SX_DRAW_TEXT = 6,
    SX_DRAW_COLOUR = 7,
    SX_DRAW_LINE_STYLE = 8,
    SX_DRAW_FILL_STYLE = 9,
    SX_DRAW_CLIP = 10,
    SX_DRAW_CLEAR = 11
} SxDrawOpcode;

/** Line styles of record 8 and fill styles of record 9 (design section 19). */
enum
{
    SX_DRAW_SOLID = 1,
    SX_DRAW_DASHED = 2,
    SX_DRAW_DOTTED = 3,
    SX_DRAW_DASH_DOT = 4,
    SX_DRAW_HOLLOW = 0,
    SX_DRAW_FILLED = 1
};

/** A point as it was sent, 16.16, and the space it is in (0: none). */
typedef struct
{
    uint16_t space;
    int32_t x;
    int32_t y;
} SxDrawPoint;

/** What stays with the drawing area from one batch to the next. */
typedef struct
{
    SxDrawPoint at;        /* the current position */
    SxDrawPoint clip_from; /* space 0: no clip rectangle */
    SxDrawPoint clip_to;
    uint32_t colour; /* a colour field; 0: the element's text colour */
    uint16_t line;
    uint16_t fill;
    unsigned phase; /* where the line pattern is */
} SxDrawState;

/** A stored drawing: pieces, each length (32), space (16), form (16) and that many bytes of
 *  records. */
typedef struct
{
    uint8_t *b;
    size_t len;
    uint32_t serial;  /* counts up when what was stored is gone (record 11) */
    SxDrawState base; /* the state before the first piece */
    SxDrawState end;  /* the state after the last one */
} SxDrawing;

/** What plays records onto a picture, and how far it has come. */
typedef struct
{
    SxRaster raster;
    const SxRasterFont *font;
    int scale;
    uint32_t text_colour; /* the colour field for colour 0 */
    uint32_t (*pixel_of)(uint32_t colour);
    SxRasterPoint *points; /* room for SX_DRAWING_POINTS */
    SxDrawState state;
    size_t at;     /* bytes of the drawing played */
    size_t left;   /* of them in this piece still to play */
    uint16_t space;
    uint16_t form;
} SxPlayer;

/** @brief An empty drawing with the first state. NULL: out of memory. */
SxDrawing *sx_drawing_create(void);

/** @brief Free a drawing (NULL: nothing). */
void sx_drawing_destroy(SxDrawing *d);

/**
 * @brief Check a whole batch; nothing is drawn.
 * @param b The batch, its header first.
 * @param n Its bytes, SX_BATCH_HEADER to SX_BATCH_MAX.
 * @param detail Gets the offset in the batch of the field at fault.
 * @return An SxWinStatus.
 */
int sx_drawing_check(const uint8_t *b, size_t n, uint16_t *detail);

/**
 * @brief Store a checked batch; with a CLEAR in it what was before the last one goes.
 * @return SX_WIN_OK, or SX_WIN_TOO_MANY with nothing changed: over SX_DRAWING_MAX, or out of
 *         memory.
 */
int sx_drawing_add(SxDrawing *d, const uint8_t *b, size_t n);

/** @brief Begin a player at the start of a drawing whose state there is base; pixels to 0. */
void sx_player_start(SxPlayer *p, const SxDrawState *base);

/**
 * @brief Play records.
 * @param b The drawing's bytes from p->at on; whole records.
 * @param n How many.
 * @param work How much to do: pixels and edges gone through, about; a record is never split.
 * @return true when something was played.
 */
bool sx_player_run(SxPlayer *p, const uint8_t *b, size_t n, uint64_t work);

#endif /* DRAWING_H */
