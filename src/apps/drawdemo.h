/*
 * drawdemo.h - a native demo program that draws: lines, areas, markers and text in a drawing
 * area of the window call, through the graphics library (gfx/gfx.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The drawing area follows the size of the window; the drawing is sent once, in coordinates of
 * 0 to 1, and sintranx draws it anew. The close box ends the program.
 */
#ifndef DRAWDEMO_H
#define DRAWDEMO_H

#include "native_programs.h"

#define SX_DRAWDEMO_W 480
#define SX_DRAWDEMO_H 420

/** @brief The demo as a row of the native subsystem; started by its name, "Drawing demo". */
const SxNativeProgram *sx_drawdemo_program(void);

#endif /* DRAWDEMO_H */
