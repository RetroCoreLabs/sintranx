/*
 * pointer.h - the mouse pointer: the system one, or one sintranx draws itself.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Why an own pointer: under SDL3 video driver "kmsdrm" (no window system, the boot image in
 * docs/research/bootable-linux) the pointer is a DRM cursor plane, a picture the graphics card
 * lays over the screen. SDL drops every failure on that path: KMSDRM_CreateWindow ignores the
 * result of KMSDRM_CreateCursorBO (external/SDL/src/video/kmsdrm/SDL_kmsdrmvideo.c), and
 * SDL_SetCursor ignores the result of the driver's ShowCursor (external/SDL/src/events/
 * SDL_mouse.c). So SDL cannot tell the program whether a pointer is on screen. On QEMU's
 * virtio-gpu the cursor plane is not part of the screen picture at all: the guest sends it to
 * QEMU apart from the screen, and what QEMU's viewer does with it is up to the viewer. An own
 * pointer is drawn into every frame, so it is on screen wherever the frame is.
 *
 * Choice: sx_pointer_own decides from what SDL reports; --pointer own|system|auto forces it.
 * With the own pointer the system cursor is hidden (SDL_HideCursor), so two never show.
 */
#ifndef SX_POINTER_H
#define SX_POINTER_H

#include <stdbool.h>

#include <SDL3/SDL.h>

typedef enum
{
    SX_POINTER_AUTO = 0, /* decide from SDL (sx_pointer_own) */
    SX_POINTER_OWN,      /* always draw our own pointer */
    SX_POINTER_SYSTEM,   /* always the system cursor */
} SxPointerMode;

/* Width and height of the arrow in pixels; its hot spot (the tip) is at 0,0. */
#define SX_POINTER_WIDTH 12
#define SX_POINTER_HEIGHT 19

/* What a pixel of the arrow is. */
typedef enum
{
    SX_POINTER_CLEAR = 0, /* not part of the arrow */
    SX_POINTER_EDGE,      /* black outline */
    SX_POINTER_FILL,      /* white inside */
} SxPointerPixel;

/* "auto", "own" or "system" to its mode. Returns false (mode unchanged) for any other text or
 * NULL. */
bool sx_pointer_mode_parse(const char *text, SxPointerMode *mode);

/* True when sintranx must draw its own pointer: mode OWN; or mode AUTO and either SDL has no
 * default cursor (have_default_cursor false: the driver makes no cursors) or the video driver is
 * "kmsdrm" (see the top of this file). video_driver is SDL_GetCurrentVideoDriver() and may be
 * NULL. Mode SYSTEM: false. */
bool sx_pointer_own(SxPointerMode mode, const char *video_driver, bool have_default_cursor);

/* The arrow pixel at x,y counted from the hot spot; CLEAR outside the arrow. */
SxPointerPixel sx_pointer_pixel(int x, int y);

/* Draws the arrow with its tip at x,y. Call it last in a frame, before SDL_RenderPresent. */
void sx_pointer_draw(SDL_Renderer *r, float x, float y);

#endif /* SX_POINTER_H */
