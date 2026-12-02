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
 * Runs on a thread of its own, as an emulated program would, and talks only through the call
 * record (sx_win_call) and the wait (sx_win_wait): no desktop function is used. It opens a
 * window with a label and two buttons; "Click me" counts clicks into the label; "Close", or the
 * window's close box, closes the window and ends the program.
 */
#ifndef WINDEMO_H
#define WINDEMO_H

#include <stdbool.h>
#include <stdint.h>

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
 * @brief Start the demo program.
 * @param w The window service.
 * @param owner The program's owner number (not 0, not used by another program).
 * @return The program, or NULL (bad arguments, out of memory, no thread).
 */
SxWinDemo *sx_windemo_start(SxWinService *w, uint32_t owner);

/** @brief True while the program runs. */
bool sx_windemo_running(const SxWinDemo *d);

/** @brief Clicks counted so far. */
int sx_windemo_clicks(const SxWinDemo *d);

/**
 * @brief Stop the program if it still runs (as a program is stopped: everything it holds is
 *        released and its wait woken), wait for its thread and free it (NULL: nothing).
 */
void sx_windemo_stop(SxWinService *w, SxWinDemo *d);

#endif /* WINDEMO_H */
