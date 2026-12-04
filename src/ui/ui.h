/*
 * ui.h - the screen elements native sintranx programs draw with: a theme, a list with a title,
 * and a text panel.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-02 (src/docs/plan-native-apps.md step 3): our own elements, simple
 * for now, with every colour and size in one theme record so the UI style guide can change the
 * look in one place later. Text is SDL's built-in 8 x 8 font, drawn at the theme's scale.
 *
 * Drawing needs a renderer; the layout and hit functions do not, so they are unit-tested.
 */
#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "wm.h"

/** An RGB colour. */
typedef struct
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
} SxColour;

/** Every colour and size the elements use. */
typedef struct
{
    SxColour background;    /* behind everything */
    SxColour panel;         /* a list or panel's body */
    SxColour heading;       /* a list or panel's title row */
    SxColour heading_text;
    SxColour text;
    SxColour dim_text;      /* hints, empty lists */
    SxColour selected;      /* the selected row */
    SxColour selected_text;
    SxColour line;          /* the line between elements */
    int scale;              /* the 8 x 8 font drawn this many times bigger */
    int pad;                /* space inside an element, pixels */
} SxTheme;

/** @brief The theme sintranx uses until the style guide sets one. */
const SxTheme *sx_ui_default_theme(void);

/** @brief Height of one text row of a list or panel, pixels. */
int sx_ui_row_h(const SxTheme *t);

/** @brief Width of one character, pixels. */
int sx_ui_char_w(const SxTheme *t);

/**
 * @brief Which row of a list a point hits.
 * @param t The theme.
 * @param area The list's rectangle (title row included).
 * @param scroll The first row shown.
 * @param count Rows in the list.
 * @param x Point, desktop pixels.
 * @param y Point, desktop pixels.
 * @return The row index, or -1 for the title row, outside the list or below its last row.
 */
int sx_ui_list_hit(const SxTheme *t, SxRect area, int scroll, size_t count, int x, int y);

/** @brief How many rows a list shows below its title. */
int sx_ui_list_visible(const SxTheme *t, SxRect area);

/**
 * @brief The scroll that keeps row `selected` in view, starting from `scroll`.
 */
int sx_ui_list_follow(const SxTheme *t, SxRect area, int scroll, int selected);

/** @brief Fill a rectangle with a colour. */
void sx_ui_fill(SDL_Renderer *r, SxRect rc, SxColour c);

/** @brief Text at x, y in the theme's font, cut at max_chars (0: no cut). */
void sx_ui_text(SDL_Renderer *r, const SxTheme *t, int x, int y, SxColour c, const char *s,
                size_t max_chars);

/**
 * @brief A list: a title row, then rows from `scroll`, the selected one highlighted.
 * @param empty Text shown when count is 0 (NULL: nothing).
 */
void sx_ui_list(SDL_Renderer *r, const SxTheme *t, SxRect area, const char *title,
                const char *const *rows, size_t count, int selected, int scroll,
                const char *empty);

/** @brief A panel: a title row, then lines of text. */
void sx_ui_panel(SDL_Renderer *r, const SxTheme *t, SxRect area, const char *title,
                 const char *const *lines, size_t count);

/**
 * @brief Break a text into lines of at most `cols` characters, at spaces; a word longer than a
 *        line is cut at the line's end. The spaces at a break are dropped.
 * @param s The text, one byte a character.
 * @param len Its length.
 * @param cols Characters a line holds.
 * @param starts Receives where each line starts (the first `max` lines).
 * @param lens Receives each line's length (the first `max` lines).
 * @param max Room in starts and lens; 0 only counts.
 * @return How many lines the whole text needs (may be more than max); 0 for an empty text.
 */
size_t sx_ui_wrap(const uint8_t *s, size_t len, size_t cols, size_t *starts, size_t *lens,
                  size_t max);

#endif /* UI_H */
