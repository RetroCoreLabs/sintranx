/*
 * wincalls.h - MON 175B for a native program: one routine a call (window-call-design.md).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The program's call memory (proc/proc.h) has the request block at 0 and a text at
 * SX_CALLS_TEXT_AT; each routine fills both and makes the call on the calling thread, which is
 * the program's own.
 */
#ifndef WINCALLS_H
#define WINCALLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ui.h"
#include "wincall.h"

#define SX_CALLS_TEXT_AT SX_WIN_BLOCK_MAX
#define SX_CALLS_MEMORY  (SX_CALLS_TEXT_AT + SX_WIN_TEXT_MAX)

/** Who calls. */
typedef struct
{
    SxWinService *w;
    uint32_t number;        /* the process record's */
    uint8_t *memory;        /* SX_CALLS_MEMORY bytes, the record's */
    const SxWinMemory *mem; /* access to it, the record's */
    const char *who;        /* the program's name, first in its question boxes' titles; NULL none */
    uint16_t box_flags;     /* added to its question boxes' flags: SX_WIN_FLAG_SYSTEM or 0 */
} SxCalls;

/** An event. */
typedef struct
{
    uint16_t kind; /* SxWinEventKind */
    uint32_t window;
    uint32_t element;
    uint16_t x;
    uint16_t y;
    uint16_t key; /* KEY: SxWinKey, 0 for a character */
    uint16_t character;
    uint32_t value;
} SxCallsEvent;

/** @brief OPEN-WINDOW. The handle, 0 when refused. */
uint32_t sx_calls_open(SxCalls *c, int w, int h, uint16_t flags, const char *title);

/** @brief CLOSE-WINDOW; what is in it goes too. */
void sx_calls_close(SxCalls *c, uint32_t window);

/** @brief REFUSE-CLOSE: the program keeps the window it was asked to close (CLOSE event). */
void sx_calls_refuse_close(SxCalls *c, uint32_t window);

/** @brief SET-TITLE. */
void sx_calls_title(SxCalls *c, uint32_t window, const char *title);

/** @brief CREATE-ELEMENT; w and h 0: natural. The handle, 0 when refused. */
uint32_t sx_calls_create(SxCalls *c, SxWinElementKind kind, uint32_t parent, SxRect r,
                         const char *text);

/** @brief SET-TEXT of a label, button or field. */
void sx_calls_set_text(SxCalls *c, uint32_t handle, const char *text);

/** @brief GET-TEXT of a field into out, ended with a zero, cut at size. */
void sx_calls_get_text(SxCalls *c, uint32_t field, char *out, size_t size);

/** @brief SET-PROPERTY. The status. */
int sx_calls_set(SxCalls *c, uint32_t handle, SxWinProperty property, uint32_t value);

/** @brief GET-PROPERTY; 0 when refused. */
uint32_t sx_calls_get(SxCalls *c, uint32_t handle, SxWinProperty property);

/** @brief EDIT-TEXT. The status; the answer is an event. */
int sx_calls_edit(SxCalls *c, uint32_t handle, SxWinEdit edit);

/** @brief Replace the whole text of a text area. 0, or -1 when a piece was refused. */
int sx_calls_put_area(SxCalls *c, uint32_t area, const uint8_t *text, size_t length);

/**
 * @brief 600 SET-PICTURE: a picture element's pixels, 4 bytes a pixel R G B A, row by row;
 *        length must be the element's width * height * 4 and at most SX_WIN_TEXT_MAX here.
 * @return The call's status; SX_WIN_BAD_SIZE when length is over SX_WIN_TEXT_MAX.
 */
int sx_calls_picture(SxCalls *c, uint32_t picture, const uint8_t *pixels, size_t length);

/** @brief Read the whole text of a text area (SDL_free it; never NULL on success). 0 or -1. */
int sx_calls_read_area(SxCalls *c, uint32_t area, uint8_t **text, size_t *length);

/** @brief Put a row last in a list. */
void sx_calls_add_row(SxCalls *c, uint32_t list, const char *text);

/** @brief Take all rows out of a list. */
void sx_calls_clear_rows(SxCalls *c, uint32_t list);

/** @brief SET-TIMER, repeating. */
void sx_calls_timer(SxCalls *c, uint32_t ms);

/** @brief WAIT-EVENT with no time limit. False: the program is being stopped. */
bool sx_calls_wait(SxCalls *c, SxCallsEvent *out);

/* ---- layout: sizes measured from the text, so nothing a tool shows is cut ---- */

/** The spacing grid every tool window uses, pixels. */
#define SX_CALLS_MARGIN 12 /* from the window's edge */
#define SX_CALLS_GAP    8  /* between elements on a row */
#define SX_CALLS_LINE   34 /* from one row of controls to the next */

/** @brief Width a button needs to show its text whole (what width 0 gives it). */
int sx_calls_button_w(const char *text);

/** @brief Width a one-line label needs to show its text whole. */
int sx_calls_label_w(const char *text);

/** @brief Width a list needs to show rows of `chars` characters whole. */
int sx_calls_list_w(size_t chars);

/** @brief Height of one row of text (a label, a button, a list row). */
int sx_calls_row_h(void);

/** @brief Rows a label `width` wide needs to show `text` whole when it wraps. */
int sx_calls_wrap_rows(const char *text, int width);

/**
 * @brief Text cells in columns: each cell left-aligned and padded to its width, one space
 *        between columns, the last one not padded; a list header and its rows built with the
 *        same widths line up.
 */
void sx_calls_columns(char *out, size_t n, const int *widths, const char *const *cells,
                      size_t count);

#endif /* WINCALLS_H */
