/*
 * pointer.c - the mouse pointer sintranx draws itself (pointer.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "pointer.h"

#include <string.h>

/* The arrow, one string per row from the tip down: '#' black outline, 'o' white inside,
 * '.' clear. Drawn by hand after the usual left-pointing desktop arrow. */
static const char *const ARROW[SX_POINTER_HEIGHT] = {
    "#...........", /*  0: the tip, the hot spot */
    "##..........", "#o#.........", "#oo#........", "#ooo#.......", "#oooo#......",
    "#ooooo#.....", "#oooooo#....", "#ooooooo#...", "#oooooooo#..", "#ooooooooo#.",
    "#oooooo#####", "#ooo#oo#....", "#oo##oo#....", "#o#..#oo#...", "##...#oo#...",
    "#.....#oo#..", "......#oo#..", ".......##...",
};

bool sx_pointer_mode_parse(const char *text, SxPointerMode *mode)
{
    if (text == NULL || mode == NULL)
    {
        return false;
    }
    if (strcmp(text, "auto") == 0)
    {
        *mode = SX_POINTER_AUTO;
    }
    else if (strcmp(text, "own") == 0)
    {
        *mode = SX_POINTER_OWN;
    }
    else if (strcmp(text, "system") == 0)
    {
        *mode = SX_POINTER_SYSTEM;
    }
    else
    {
        return false;
    }
    return true;
}

bool sx_pointer_own(SxPointerMode mode, const char *video_driver, bool have_default_cursor)
{
    if (mode == SX_POINTER_OWN)
    {
        return true;
    }
    if (mode == SX_POINTER_SYSTEM)
    {
        return false;
    }
    if (!have_default_cursor)
    {
        return true; /* the driver makes no cursors: nothing else would show one */
    }
    /* kmsdrm: SDL cannot say whether its cursor plane shows (pointer.h). */
    return (video_driver != NULL) && (strcmp(video_driver, "kmsdrm") == 0);
}

SxPointerPixel sx_pointer_pixel(int x, int y)
{
    if (x < 0 || y < 0 || x >= SX_POINTER_WIDTH || y >= SX_POINTER_HEIGHT)
    {
        return SX_POINTER_CLEAR;
    }
    switch (ARROW[y][x])
    {
    case '#':
        return SX_POINTER_EDGE;
    case 'o':
        return SX_POINTER_FILL;
    default:
        return SX_POINTER_CLEAR;
    }
}

void sx_pointer_draw(SDL_Renderer *r, float x, float y)
{
    (void)SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    for (int py = 0; py < SX_POINTER_HEIGHT; py++)
    {
        for (int px = 0; px < SX_POINTER_WIDTH; px++)
        {
            const SxPointerPixel p = sx_pointer_pixel(px, py);
            if (p == SX_POINTER_CLEAR)
            {
                continue;
            }
            const Uint8 v = (p == SX_POINTER_FILL) ? 255 : 0;
            (void)SDL_SetRenderDrawColor(r, v, v, v, 255);
            const SDL_FRect dot = {x + (float)px, y + (float)py, 1.0f, 1.0f};
            (void)SDL_RenderFillRect(r, &dot);
        }
    }
}
