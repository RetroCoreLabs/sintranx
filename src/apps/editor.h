/*
 * editor.h - the text editor, a native program on MON 175B (src/docs/plan-editor.md).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * It runs on its own thread with a session of its own, as the runner's user, and reads and
 * writes files only through the native door (native/nativetext.h). Cut, copy, paste, undo,
 * national characters and the recovery copy are not built.
 */
#ifndef EDITOR_H
#define EDITOR_H

#include <stdbool.h>

#include "proc.h"
#include "run.h"
#include "wincall.h"

#define SX_EDITOR_W 800
#define SX_EDITOR_H 480

typedef struct SxEditor SxEditor;

/**
 * @brief Start the editor (UI thread).
 * @param t The process table; it must outlive the program.
 * @param w The window service (the table's).
 * @param r The runner; its current user is who the editor runs as.
 * @param spec A file to open, or NULL for a new text.
 * @return The program, or NULL (bad arguments, no session, no record, no thread).
 */
SxEditor *sx_editor_start(SxProcTable *t, SxWinService *w, SxRunner *r, const char *spec);

/** @brief True while the program runs. */
bool sx_editor_running(const SxEditor *e);

/**
 * @brief Stop the program if it still runs, wait for its thread, close its file, end its record
 *        and its session and free it (NULL: nothing). Text not saved is lost.
 */
void sx_editor_stop(SxEditor *e);

#endif /* EDITOR_H */
