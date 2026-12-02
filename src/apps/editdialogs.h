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

/* Every dialog: buttons in a row at the bottom, the first at X, the next STEP further. */
#define SX_DLG_BUTTON_X           12
#define SX_DLG_BUTTON_STEP        200
#define SX_DLG_BUTTON_FROM_BOTTOM 40 /* from the bottom edge to a button's top */

/* The question and message box. */
#define SX_DLG_ASK_W 620
#define SX_DLG_ASK_H 180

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
 * @brief A text and one to three buttons.
 * @param buttons Their texts, NULL for none.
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
