/*
 * editdialogs.h - the text editor's dialogs, windows of their own on MON 175B (wincalls.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * A dialog runs until it is answered; events of the program's other windows are dropped
 * meanwhile, and the editor keeps its text area disabled. The place of each element is here,
 * in window content pixels, so the tests can click there.
 */
#ifndef EDITDIALOGS_H
#define EDITDIALOGS_H

#include "native.h"
#include "nativetext.h"
#include "wincalls.h"

/* Every dialog: buttons in a row at the bottom, each as wide as its text, the last one X from
 * the right edge and GAP between them (sx_dlg_button_rect). Cancel is always the last one. */
#define SX_DLG_BUTTON_X           12 /* also the left edge of the texts */
#define SX_DLG_BUTTON_GAP         12
#define SX_DLG_BUTTON_FROM_BOTTOM 40 /* from the bottom edge to a button's top */

/* The question and message box: an icon at the left, the text beside it. */
#define SX_DLG_ASK_W  620
#define SX_DLG_ASK_H  180
#define SX_DLG_ICON   48 /* the icon's square, pixels */
#define SX_DLG_TEXT_X (SX_DLG_BUTTON_X + SX_DLG_ICON + SX_DLG_BUTTON_X)

/**
 * @brief Where a dialog's button is: as wide as its text (an element's natural width), the row
 *        placed from the bottom right corner with even gaps.
 * @param window_w The window's content width, pixels.
 * @param window_h Its content height.
 * @param texts The buttons' texts, from left to right; at least count of them.
 * @param count How many buttons.
 * @param index Which one.
 * @return Its rectangle; all zero when index is not below count.
 */
SxRect sx_dlg_button_rect(int window_w, int window_h, const char *const texts[], size_t count,
                          size_t index);

/**
 * @brief A question box's title: "who: title" when the program has a name (SxCalls.who).
 * @param out Gets it.
 * @param size Room in out.
 */
void sx_dlg_title(const SxCalls *c, const char *title, char *out, size_t size);

/* Open and Save as. */
#define SX_DLG_FILE_W  700
#define SX_DLG_FILE_H  440
#define SX_DLG_USERS_X 12
#define SX_DLG_FILES_X 240
#define SX_DLG_LISTS_Y 12
#define SX_DLG_LISTS_H 300
#define SX_DLG_FIELD_Y 326

/* Find. */
#define SX_DLG_FIND_W 560
#define SX_DLG_FIND_H 130

/* How a dialog was answered: the button's place from 0, or: */
#define SX_DLG_CANCEL  (-1) /* ESC or the close box */
#define SX_DLG_STOPPED (-2) /* the program is being stopped */

/**
 * @brief A question box (SX_WIN_FLAG_QUESTION, or the caller's SxCalls.box_flags): an icon, a
 *        text and one to three buttons. Enter chooses the first button, Esc and the close box
 *        are Cancel. One button: a warning mark; more: a question mark.
 * @param title After the program's name in the title (sx_dlg_title).
 * @param buttons Their texts, NULL for none; a Cancel button is the last one.
 * @return The button's place, or SX_DLG_CANCEL or SX_DLG_STOPPED.
 */
int sx_dlg_ask(SxCalls *c, const char *title, const char *text, const char *const buttons[3]);

/**
 * @brief Choose a file: the users, the files of the chosen one that the caller may see, a name.
 * @param me The user shown first.
 * @param accept The accept button's text.
 * @param spec The name shown first; gets the name.
 * @return 0 accepted, or SX_DLG_CANCEL or SX_DLG_STOPPED.
 */
int sx_dlg_file(SxCalls *c, SxNative *door, const char *me, const char *title, const char *accept,
                char spec[SX_NATIVE_SPEC_MAX]);

#define SX_DLG_REFUSED_MAX 80

/** @brief Why an edit was refused (a SX_WIN_EV_REFUSED event), in words. */
void sx_dlg_refused(const SxCallsEvent *e, char out[SX_DLG_REFUSED_MAX]);

/** A Find dialog. */
typedef struct
{
    uint32_t window;
    uint32_t field;
    uint32_t note;
    uint32_t next;
    uint32_t close;
} SxFindDialog;

/** @brief Open it with a text in the field. False when refused. */
bool sx_dlg_find_open(SxCalls *c, SxFindDialog *f, const char *text);

/** @brief Wait: 0 find next (text gets the field), SX_DLG_CANCEL or SX_DLG_STOPPED. */
int sx_dlg_find_wait(SxCalls *c, SxFindDialog *f, char *text, size_t size);

#endif /* EDITDIALOGS_H */
