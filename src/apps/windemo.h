/*
 * windemo.h - a native demo program that uses MON 175B, the window call (win/wincall.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Runs on a thread of its own, as an emulated program would, and talks only through request
 * blocks in its own memory (sx_win_mon175): no desktop function is used. It opens a
 * window with a label and two buttons; "Click me" counts clicks into the label; "Close", or the
 * window's close box, closes the window and ends the program. Its number, its memory and its
 * line in the task list come from its process record (proc/proc.h).
 */
#ifndef WINDEMO_H
#define WINDEMO_H

#include <stdbool.h>

#include "proc.h"
#include "wincall.h"

/* Where the demo puts its elements, window content pixels (tests click there). */
#define SX_WINDEMO_W         480
#define SX_WINDEMO_H         200
#define SX_WINDEMO_LABEL_X   20
#define SX_WINDEMO_LABEL_Y   20
#define SX_WINDEMO_CLICK_X   20
#define SX_WINDEMO_CLICK_Y   80
#define SX_WINDEMO_CLOSE_X   240
#define SX_WINDEMO_CLOSE_Y   80

typedef struct SxWinDemo SxWinDemo;

/**
 * @brief Start the demo program: make its process record, then run it on its own thread.
 * @param t The process table the record is made in; it must outlive the program.
 * @param w The window service (the table's).
 * @param user The user it runs as.
 * @return The program, or NULL (bad arguments, no record, out of memory, no thread).
 */
SxWinDemo *sx_windemo_start(SxProcTable *t, SxWinService *w, const char *user);

/** @brief True while the program runs. */
bool sx_windemo_running(const SxWinDemo *d);

/** @brief Clicks counted so far. */
int sx_windemo_clicks(const SxWinDemo *d);

/**
 * @brief Stop the program if it still runs (sx_proc_stop), wait for its thread, end its record
 *        (sx_proc_end: all it holds is released) and free it (NULL: nothing).
 */
void sx_windemo_stop(SxWinDemo *d);

#endif /* WINDEMO_H */
