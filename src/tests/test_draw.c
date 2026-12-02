/*
 * test_draw.c - the drawing core (draw/raster.h) and the drawing stream (win/drawing.h), against
 * pixels and errors written out by hand.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "raster.h"
#include "test.h"

#define W 8
#define H 8
#define INK 7u

static uint32_t s_pixels[W * H];

static SxRaster blank(void)
{
    memset(s_pixels, 0, sizeof s_pixels);
    SxRaster r = {.pixels = s_pixels, .w = W, .h = H};
    sx_raster_clip_none(&r);
    return r;
}

/* The picture against rows of '#' and '.', written by hand. */
static void same(const char *name, const char *const rows[H])
{
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
        {
            const uint32_t want = (rows[y][x] == '#') ? INK : 0;
            if (s_pixels[y * W + x] != want)
            {
                printf("%s: %d,%d is %u\n", name, x, y, (unsigned)s_pixels[y * W + x]);
                CHECK(false);
            }
        }
    }
}

static void line(SxRaster *r, int x0, int y0, int x1, int y1, uint16_t mask)
{
    unsigned phase = 0;
    sx_raster_line(r, (SxRasterPoint){x0, y0}, (SxRasterPoint){x1, y1}, mask, &phase, INK);
}

static void test_lines(void)
{
    SxRaster r = blank();
    line(&r, 0, 0, 7, 0, SX_RASTER_SOLID);
    line(&r, 1, 2, 5, 4, SX_RASTER_SOLID); /* half a pixel down a column: ties go down */
    line(&r, 3, 6, 3, 6, SX_RASTER_SOLID);
    line(&r, 7, 7, 6, 4, SX_RASTER_SOLID); /* steep, from its lower end */
    static const char *const ROWS[H] = {"########", "........", ".#......", "..##....",
                                        "....###.", "......#.", "...#...#", ".......#"};
    same("lines", ROWS);
    r = blank();
    line(&r, 5, 4, 1, 2, SX_RASTER_SOLID); /* the same pixels from the other end */
    static const char *const BACK[H] = {"........", "........", ".#......", "..##....",
                                        "....##..", "........", "........", "........"};
    same("back", BACK);
}

static void test_dashes(void)
{
    SxRaster r = blank();
    unsigned phase = 0;
    sx_raster_line(&r, (SxRasterPoint){0, 0}, (SxRasterPoint){2, 0}, 0x0F0F, &phase, INK);
    CHECK(phase == 3);
    sx_raster_line(&r, (SxRasterPoint){0, 1}, (SxRasterPoint){7, 1}, 0x0F0F, &phase, INK);
    CHECK(phase == 11);
    /* a line from far left: the picture's first column is the line's pixel 1000003 */
    phase = 0;
    sx_raster_line(&r, (SxRasterPoint){-1000003, 3}, (SxRasterPoint){1000000, 3}, 0x0F0F, &phase,
                   INK);
    CHECK(phase == 2000004u % 16u);
    static const char *const ROWS[H] = {"###.....", "#....###", "........", "#....###",
                                        "........", "........", "........", "........"};
    same("dashes", ROWS);
}

static void test_clip(void)
{
    SxRaster r = blank();
    sx_raster_clip(&r, (SxRasterPoint){5, 4}, (SxRasterPoint){2, 1});
    line(&r, -100, -100, 100, 100, SX_RASTER_SOLID);
    line(&r, 0, 1, 7, 1, SX_RASTER_SOLID);
    const SxRasterPoint all[] = {{-9, 3}, {99, 3}, {99, 99}, {-9, 99}};
    sx_raster_polygon(&r, all, 4, INK);
    static const char *const ROWS[H] = {"........", "..####..", "..#.....", "..####..",
                                        "..####..", "........", "........", "........"};
    same("clip", ROWS);
    r = blank();
    sx_raster_clip(&r, (SxRasterPoint){9, 9}, (SxRasterPoint){12, 12}); /* outside: nothing */
    line(&r, 0, 0, 7, 7, SX_RASTER_SOLID);
    sx_raster_polygon(&r, all, 4, INK);
    static const char *const NONE[H] = {"........", "........", "........", "........",
                                        "........", "........", "........", "........"};
    same("outside", NONE);
}

static void test_polygons(void)
{
    SxRaster r = blank();
    const SxRasterPoint triangle[] = {{0, 0}, {6, 0}, {0, 6}};
    sx_raster_polygon(&r, triangle, 3, INK);
    static const char *const TRI[H] = {"#######.", "######..", "#####...", "####....",
                                       "###.....", "##......", "#.......", "........"};
    same("triangle", TRI);
    r = blank();
    /* a square in a square, one figure: the inner one is a hole, its edges drawn */
    const SxRasterPoint ring[] = {{0, 0}, {7, 0}, {7, 7}, {0, 7}, {0, 0},
                                  {2, 2}, {5, 2}, {5, 5}, {2, 5}, {2, 2}};
    sx_raster_polygon(&r, ring, 10, INK);
    static const char *const RING[H] = {"########", "########", "########", "###..###",
                                        "###..###", "########", "########", "########"};
    same("ring", RING);
    r = blank();
    const SxRasterPoint few[] = {{1, 1}, {4, 1}};
    sx_raster_polygon(&r, few, 2, INK);
    sx_raster_polygon(&r, (const SxRasterPoint[]){{6, 6}}, 1, INK);
    sx_raster_outline(&r, (const SxRasterPoint[]){{0, 3}, {3, 3}, {3, 6}, {0, 6}}, 4, INK);
    static const char *const FEW[H] = {"........", ".####...", "........", "####....",
                                       "#..#....", "#..#....", "####..#.", "........"};
    same("few", FEW);
    r = blank();
    /* corners far outside, to the right and to the left of the picture */
    const SxRasterPoint far[] = {{-60000000, 2}, {60000000, 2}, {60000000, 4}, {-60000000, 4}};
    sx_raster_polygon(&r, far, 4, INK);
    static const char *const FAR[H] = {"........", "........", "########", "########",
                                       "########", "........", "........", "........"};
    same("far", FAR);
}

static void test_core_text(void)
{
    static SxRasterFont font;
    memset(&font, 0, sizeof font);
    font.rows['A'][0] = 0x80; /* the top left pixel */
    font.rows['A'][3] = 0x03; /* the two rightmost of the fourth row */
    SxRaster r = blank();
    sx_raster_text(&r, (SxRasterPoint){-6, 1}, &font, 1, (const uint8_t *)"AA", 2, INK);
    static const char *const ONE[H] = {"........", "..#.....", "........", "........",
                                       "##......", "........", "........", "........"};
    same("text", ONE);
    r = blank();
    sx_raster_text(&r, (SxRasterPoint){0, 0}, &font, 2, (const uint8_t *)"A", 1, INK);
    static const char *const TWO[H] = {"##......", "##......", "........", "........",
                                       "........", "........", "........", "........"};
    same("text twice as big", TWO);
}

const TestCase draw_tests[] = {
    {"draw_lines", test_lines},
    {"draw_dashes", test_dashes},
    {"draw_clip", test_clip},
    {"draw_polygons", test_polygons},
    {"draw_core_text", test_core_text},
    {NULL, NULL},
};
