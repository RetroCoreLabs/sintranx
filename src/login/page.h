/*
 * page.h - the log-in page: a full-screen form of the desktop itself, with a few fields, two
 * buttons, a line for what went wrong and the users whose session is locked.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md section 5. Not drawn through MON 175B: no program may draw a log-in
 * page. The page keeps what is typed and which part has the keyboard; what a button does is the
 * caller's. UI thread only.
 */
#ifndef SX_PAGE_H
#define SX_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ui.h"

#define SX_PAGE_FIELDS_MAX  3
#define SX_PAGE_BUTTONS_MAX 2
#define SX_PAGE_TEXT_MAX    63 /* characters in a field */
#define SX_PAGE_NAMES_MAX   8  /* locked users shown */
#define SX_PAGE_NAME_MAX    31
#define SX_PAGE_LINE_MAX    95 /* characters in a line of text */
#define SX_PAGE_NOTES_MAX   4

typedef struct
{
    const char *label;
    bool secret; /* shown as stars */
    char text[SX_PAGE_TEXT_MAX + 1];
} SxPageField;

typedef struct
{
    char heading[SX_PAGE_LINE_MAX + 1]; /* the name of the system */
    SxPageField fields[SX_PAGE_FIELDS_MAX];
    int field_count;
    const char *buttons[SX_PAGE_BUTTONS_MAX];
    int button_count;
    int focus;    /* a field, then the buttons */
    size_t caret; /* in the field with the keyboard */
    bool busy;    /* keys and clicks do nothing */
    char error[SX_PAGE_LINE_MAX + 1];
    char notes[SX_PAGE_NOTES_MAX][SX_PAGE_LINE_MAX + 1]; /* below the form; "" none */
    char locked[SX_PAGE_NAMES_MAX][SX_PAGE_NAME_MAX + 1];
    int locked_count;
} SxPage;

/* The keys a page takes beside typed characters. */
typedef enum
{
    SX_PAGE_KEY_NONE = 0,
    SX_PAGE_KEY_TAB,
    SX_PAGE_KEY_BACKTAB,
    SX_PAGE_KEY_ENTER,
    SX_PAGE_KEY_BACKSPACE,
    SX_PAGE_KEY_DELETE,
    SX_PAGE_KEY_LEFT,
    SX_PAGE_KEY_RIGHT,
    SX_PAGE_KEY_HOME,
    SX_PAGE_KEY_END,
    SX_PAGE_KEY_UP,
    SX_PAGE_KEY_DOWN
} SxPageKey;

/**
 * @brief Make an empty page. Texts given to it are kept by the caller.
 * @param p The page.
 * @param heading The name of the system.
 */
void sx_page_init(SxPage *p, const char *heading);

/** @brief Add a field; -1 when there is no room. */
int sx_page_add_field(SxPage *p, const char *label, bool secret);

/** @brief Add a button; the first is the one ENTER presses. -1 when there is no room. */
int sx_page_add_button(SxPage *p, const char *label);

/** @brief Give the keyboard to a field or button (fields first), the caret at its end. */
void sx_page_set_focus(SxPage *p, int focus);

/** @brief Show what went wrong; "" takes it away. */
void sx_page_set_error(SxPage *p, const char *text);

/** @brief Empty a field, also in memory. */
void sx_page_wipe(SxPage *p, int field);

/**
 * @brief A key. TAB, UP and DOWN move; ENTER in a field goes to the next one, in the last field
 *        it presses the first button, on a button that one.
 * @return The button pressed, -1 none.
 */
int sx_page_key(SxPage *p, SxPageKey key);

/**
 * @brief Typed text: characters 040B to 176B go into the field, a space presses a button.
 * @return The button pressed, -1 none.
 */
int sx_page_text(SxPage *p, const char *utf8);

/**
 * @brief A click. A field gets the keyboard; a locked user's name goes into the first field.
 * @param w The desktop's width.
 * @param h The desktop's height.
 * @param x Point.
 * @param y Point.
 * @return The button pressed, -1 none.
 */
int sx_page_click(SxPage *p, int w, int h, int x, int y);

/** @brief Where a field's box is. */
SxRect sx_page_field_rect(const SxPage *p, int w, int h, int field);

/** @brief Where a button is. */
SxRect sx_page_button_rect(const SxPage *p, int w, int h, int button);

/** @brief Where a locked user's name is. */
SxRect sx_page_locked_rect(const SxPage *p, int w, int h, int index);

/** @brief Draw the page over the whole desktop. */
void sx_page_draw(SDL_Renderer *r, const SxPage *p, int w, int h, bool blink);

#endif /* SX_PAGE_H */
