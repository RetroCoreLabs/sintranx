/*
 * gfx.h - the sintranx graphics library, native build: the request block of every function of
 * MON 175B, float to fixed point, and the drawing batch.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The routines are those of src/docs/graphics-library.md ("the description"); the ND-100 and
 * ND-500 build is src/gfx/nd/SXGFX.PLNC, its entry names stand in brackets below. The same
 * arguments give the same bytes in all three (tests/test_gfx.c).
 *
 * A 16-bit field takes -32768 to 65535. Outputs of a call are read with sx_win_get16 and
 * sx_win_get32.
 */
#ifndef GFX_H
#define GFX_H

#include <stddef.h>
#include <stdint.h>

#include "wincall.h"

/** The library's own errors; the call's (SxWinStatus) are handed on as they are. */
typedef enum
{
    SX_GFX_TOO_BIG = -101,   /* a value too big for its field or its fixed-point form */
    SX_GFX_TOO_LONG = -102,  /* a record that fits in no batch of this size */
    SX_GFX_TOO_SMALL = -103, /* the block or batch array is too small */
    SX_GFX_NOT_OPEN = -104   /* the batch was not begun */
} SxGfxStatus;

/** The spaces and number forms of a batch (design section 10). */
enum
{
    SX_GFX_SPACE_PIXELS = 1,
    SX_GFX_SPACE_NDC = 2,
    SX_GFX_FORM_16 = 1, /* 1.0 = 16384 */
    SX_GFX_FORM_32 = 2  /* 16.16 */
};

#define SX_GFX_SUBMIT_BATCH 0401

/** A request block: where it is and its room in bytes. */
typedef struct
{
    uint8_t *bytes;
    size_t room;
} SxGfxBlock;

/** A text: its address in the program's memory and its length in bytes. */
typedef struct
{
    uint32_t address;
    int32_t length;
} SxGfxText;

/** CREATE-ELEMENT's fields. */
typedef struct
{
    int32_t kind;
    uint32_t parent;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    SxGfxText text;
} SxGfxElement;

/* ---- request blocks: one routine a function ----
 * Each writes the block whole, reserved and output fields zero. After SX_GFX_TOO_BIG the block's
 * version is 0, so that sent by mistake it is BAD-VERSION; after SX_GFX_TOO_SMALL nothing is
 * written. */

/** @brief 0 QUERY (SGQURY, 40 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_query(SxGfxBlock b);

/** @brief 1 HELLO (SGHELO, 20 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_hello(SxGfxBlock b, int32_t version);

/** @brief 100 OPEN-WINDOW (SGOPNW, 36 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_open_window(SxGfxBlock b, int32_t width, int32_t height, int32_t flags, SxGfxText title);

/** @brief 101 CLOSE-WINDOW (SGCLSW, 20 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_close_window(SxGfxBlock b, uint32_t window);

/** @brief 102 SET-TITLE (SGTITL, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_set_title(SxGfxBlock b, uint32_t window, SxGfxText text);

/** @brief 103 MOVE-RESIZE (SGMOVE, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_move_resize(SxGfxBlock b, uint32_t window, int32_t x, int32_t y, int32_t width,
                       int32_t height);

/** @brief 104 SHOW-HIDE (SGSHOW, 24 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_show_hide(SxGfxBlock b, uint32_t window, int32_t shown);

/** @brief 200 CREATE-ELEMENT (SGMAKE, 44 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_create_element(SxGfxBlock b, const SxGfxElement *e);

/** @brief 201 DESTROY-ELEMENT (SGDEST, 20 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_destroy_element(SxGfxBlock b, uint32_t element);

/** @brief 202 SET-PROPERTY (SGPUTP, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_set_property(SxGfxBlock b, uint32_t element, int32_t number, uint32_t value);

/** @brief 203 GET-PROPERTY (SGGETP, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_get_property(SxGfxBlock b, uint32_t element, int32_t number);

/** @brief 204 SET-TEXT (SGTEXT, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_set_text(SxGfxBlock b, uint32_t element, SxGfxText text);

/** @brief 205 GET-TEXT (SGGTXT, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_get_text(SxGfxBlock b, uint32_t element, uint32_t address, int32_t room);

/** @brief 206 REPLACE-TEXT (SGREPL, 36 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_replace_text(SxGfxBlock b, uint32_t element, uint32_t start, uint32_t end,
                        SxGfxText text);

/** @brief 207 READ-TEXT (SGREAD, 32 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_read_text(SxGfxBlock b, uint32_t element, uint32_t start, uint32_t address,
                     int32_t wanted);

/** @brief 210 INSERT-ROW (SGIROW, 32 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_insert_row(SxGfxBlock b, uint32_t list, uint32_t row, SxGfxText text);

/** @brief 211 REMOVE-ROWS (SGRROW, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_remove_rows(SxGfxBlock b, uint32_t list, uint32_t row, uint32_t count);

/** @brief 212 EDIT-TEXT (SGEDIT, 24 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_edit_text(SxGfxBlock b, uint32_t element, int32_t edit);

/** @brief 300 WAIT-EVENT (SGWAIT, 56 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_wait_event(SxGfxBlock b, uint32_t ms, uint32_t mask);

/** @brief 302 SET-TIMER (SGTIMR, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_set_timer(SxGfxBlock b, uint32_t ms, int32_t flags);

/** @brief 303 CANCEL-TIMER (SGCANC, 20 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_cancel_timer(SxGfxBlock b, uint32_t timer);

/** @brief 304 FLUSH-EVENTS (SGFLSH, 20 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_flush_events(SxGfxBlock b, uint32_t mask);

/** @brief 401 SUBMIT-BATCH (SGSUBM, 28 bytes). @return 0, SX_GFX_TOO_BIG, SX_GFX_TOO_SMALL. */
int sx_gfx_submit_batch(SxGfxBlock b, uint32_t area, uint32_t address, uint32_t length);

/* ---- float to fixed point ---- */

/**
 * @brief v to 16-bit fixed point, 1.0 = 16384, to the nearest, a half upwards (SGFX16).
 * @param v The value, -2.0 to just under +2.0.
 * @param out Gets it; untouched on an error.
 * @return 0, or SX_GFX_TOO_BIG (also when v is no number).
 */
int sx_gfx_fix16(double v, int16_t *out);

/**
 * @brief v to 16.16 fixed point, to the nearest, a half upwards (SGFX32).
 * @param v The value, -32768.0 to just under +32768.0.
 * @param out Gets it; untouched on an error.
 * @return 0, or SX_GFX_TOO_BIG (also when v is no number).
 */
int sx_gfx_fix32(double v, int32_t *out);

/* ---- the drawing batch ---- */

/** Makes MON 175B: the status of the call whose block is at this address of the program. */
typedef int (*SxGfxCall)(void *context, uint32_t block);

/** Where a batch lives in the program's memory, and how it is sent. */
typedef struct
{
    SxGfxCall call;
    void *context;
    uint8_t *bytes;   /* the SUBMIT-BATCH block at 0, the stream at SX_GFX_STREAM_AT */
    uint32_t address; /* the program's address of bytes */
    size_t room;      /* bytes there */
    size_t used;      /* bytes of the stream, its header included; 0: not begun */
    uint32_t area;    /* the drawing area's handle */
} SxGfxBatch;

#define SX_GFX_STREAM_AT  32u
#define SX_GFX_STREAM_MAX 65532u /* 32766 words: what the ND builds can count in 16 bits */

/** A point. */
typedef struct
{
    double x;
    double y;
} SxGfxPoint;

/**
 * @brief Begin a batch (SGBEG). call, context, bytes, address and room are the caller's.
 * @param b The batch.
 * @param area The drawing area's handle.
 * @param space 1 pixels, 2 GKS NDC.
 * @param form 1 16-bit, 2 16.16.
 * @return 0, SX_WIN_BAD_ARGUMENT or SX_GFX_TOO_SMALL.
 */
int sx_gfx_batch_begin(SxGfxBatch *b, uint32_t area, int space, int form);

/**
 * @brief Send the batch (SGSEND). With no record in it no call is made. A batch that was
 *        refused is kept.
 * @return 0, SX_GFX_NOT_OPEN, or the call's status.
 */
int sx_gfx_batch_send(SxGfxBatch *b);

/* Each record routine below sends the batch first when the record does not fit any more, and
 * then answers with the send's status, the record not put. Nothing is put on an error:
 * SX_GFX_NOT_OPEN, SX_GFX_TOO_BIG (a value), SX_GFX_TOO_LONG, SX_WIN_BAD_ARGUMENT (a count). */

/** @brief 1 MOVE (SGMOV). @return 0 or an error. */
int sx_gfx_move(SxGfxBatch *b, double x, double y);

/** @brief 2 LINE-TO (SGLIN). @return 0 or an error. */
int sx_gfx_line(SxGfxBatch *b, double x, double y);

/** @brief 3 POLYLINE of n points (SGPLIN). @return 0 or an error. */
int sx_gfx_polyline(SxGfxBatch *b, int n, const SxGfxPoint *p);

/** @brief 4 POLYMARKER of n points (SGPMRK). @return 0 or an error. */
int sx_gfx_polymarker(SxGfxBatch *b, int n, const SxGfxPoint *p);

/** @brief 5 FILL-AREA of n points (SGFILL). @return 0 or an error. */
int sx_gfx_fill_area(SxGfxBatch *b, int n, const SxGfxPoint *p);

/** @brief 6 TEXT, length bytes inline (SGTXT). @return 0 or an error. */
int sx_gfx_text(SxGfxBatch *b, SxGfxPoint at, const uint8_t *text, size_t length);

/** @brief 7 SET-COLOUR, a colour field (SGCOL). @return 0 or an error. */
int sx_gfx_colour(SxGfxBatch *b, uint32_t colour);

/** @brief 8 SET-LINE-STYLE (SGLSTY). @return 0 or an error. */
int sx_gfx_line_style(SxGfxBatch *b, int32_t style);

/** @brief 9 SET-FILL-STYLE (SGFSTY). @return 0 or an error. */
int sx_gfx_fill_style(SxGfxBatch *b, int32_t style);

/** @brief 10 SET-CLIP-RECTANGLE, two opposite corners (SGCLIP). @return 0 or an error. */
int sx_gfx_clip(SxGfxBatch *b, SxGfxPoint from, SxGfxPoint to);

/** @brief 11 CLEAR (SGCLR). @return 0 or an error. */
int sx_gfx_clear(SxGfxBatch *b);

#endif /* GFX_H */
