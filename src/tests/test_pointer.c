/*
 * test_pointer.c - the choice between the system pointer and our own, the --pointer words, and
 * the arrow (app/pointer.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdbool.h>

#include <SDL3/SDL.h>

#include "pointer.h"
#include "test.h"

/* The three words, and that anything else leaves the mode as it was. */
static void test_parse(void)
{
    SxPointerMode m = SX_POINTER_SYSTEM;
    CHECK(sx_pointer_mode_parse("auto", &m) && m == SX_POINTER_AUTO);
    CHECK(sx_pointer_mode_parse("own", &m) && m == SX_POINTER_OWN);
    CHECK(sx_pointer_mode_parse("system", &m) && m == SX_POINTER_SYSTEM);
    CHECK(!sx_pointer_mode_parse("OWN", &m) && m == SX_POINTER_SYSTEM);
    CHECK(!sx_pointer_mode_parse("", &m) && m == SX_POINTER_SYSTEM);
    CHECK(!sx_pointer_mode_parse("owner", &m) && m == SX_POINTER_SYSTEM);
    CHECK(!sx_pointer_mode_parse(NULL, &m) && m == SX_POINTER_SYSTEM);
}

/* auto: the system cursor on a desktop driver that makes cursors; our own on kmsdrm or when
 * SDL has no default cursor. own and system win over what SDL reports. */
static void test_choice(void)
{
    CHECK(!sx_pointer_own(SX_POINTER_AUTO, "x11", true));
    CHECK(!sx_pointer_own(SX_POINTER_AUTO, "wayland", true));
    CHECK(!sx_pointer_own(SX_POINTER_AUTO, "windows", true));
    CHECK(sx_pointer_own(SX_POINTER_AUTO, "kmsdrm", true));
    CHECK(sx_pointer_own(SX_POINTER_AUTO, "x11", false));
    CHECK(sx_pointer_own(SX_POINTER_AUTO, NULL, false));
    CHECK(!sx_pointer_own(SX_POINTER_AUTO, NULL, true));
    CHECK(sx_pointer_own(SX_POINTER_OWN, "x11", true));
    CHECK(!sx_pointer_own(SX_POINTER_SYSTEM, "kmsdrm", true));
    CHECK(!sx_pointer_own(SX_POINTER_SYSTEM, NULL, false));
}

/* The tip is the hot spot; the arrow has an outline and white inside; nothing outside its box
 * or beside the tip. */
static void test_arrow(void)
{
    CHECK(sx_pointer_pixel(0, 0) == SX_POINTER_EDGE);
    CHECK(sx_pointer_pixel(0, 5) == SX_POINTER_EDGE); /* the left edge goes straight down */
    CHECK(sx_pointer_pixel(1, 3) == SX_POINTER_FILL);
    CHECK(sx_pointer_pixel(1, 0) == SX_POINTER_CLEAR);
    CHECK(sx_pointer_pixel(-1, 0) == SX_POINTER_CLEAR);
    CHECK(sx_pointer_pixel(0, -1) == SX_POINTER_CLEAR);
    CHECK(sx_pointer_pixel(SX_POINTER_WIDTH, 0) == SX_POINTER_CLEAR);
    CHECK(sx_pointer_pixel(0, SX_POINTER_HEIGHT) == SX_POINTER_CLEAR);
    int edge = 0;
    int fill = 0;
    for (int y = 0; y < SX_POINTER_HEIGHT; y++)
    {
        for (int x = 0; x < SX_POINTER_WIDTH; x++)
        {
            const SxPointerPixel p = sx_pointer_pixel(x, y);
            edge += (p == SX_POINTER_EDGE) ? 1 : 0;
            fill += (p == SX_POINTER_FILL) ? 1 : 0;
        }
    }
    CHECK(edge > 20);
    CHECK(fill > 20);
}

/* Drawn through a software renderer on a surface: black at the tip, white inside, the
 * background left alone beside the arrow. */
static void test_draw_pixels(void)
{
    SDL_Surface *s = SDL_CreateSurface(40, 40, SDL_PIXELFORMAT_RGBA32);
    CHECK(s != NULL);
    if (s == NULL)
    {
        return;
    }
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    CHECK(r != NULL);
    if (r != NULL)
    {
        (void)SDL_SetRenderDrawColor(r, 0, 0, 255, 255);
        (void)SDL_RenderClear(r);
        sx_pointer_draw(r, 10.0f, 10.0f);
        (void)SDL_RenderPresent(r);
        Uint8 red = 0;
        Uint8 green = 0;
        Uint8 blue = 0;
        Uint8 alpha = 0;
        CHECK(SDL_ReadSurfacePixel(s, 10, 10, &red, &green, &blue, &alpha));
        CHECK(red == 0 && green == 0 && blue == 0);
        CHECK(SDL_ReadSurfacePixel(s, 11, 13, &red, &green, &blue, &alpha));
        CHECK(red == 255 && green == 255 && blue == 255);
        CHECK(SDL_ReadSurfacePixel(s, 9, 10, &red, &green, &blue, &alpha));
        CHECK(red == 0 && green == 0 && blue == 255);
        CHECK(SDL_ReadSurfacePixel(s, 11, 10, &red, &green, &blue, &alpha));
        CHECK(red == 0 && green == 0 && blue == 255);
        SDL_DestroyRenderer(r);
    }
    SDL_DestroySurface(s);
}

const TestCase pointer_tests[] = {
    {"pointer_parse", test_parse},
    {"pointer_choice", test_choice},
    {"pointer_arrow", test_arrow},
    {"pointer_draw_pixels", test_draw_pixels},
    {NULL, NULL},
};
