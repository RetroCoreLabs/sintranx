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

#include <SDL3/SDL.h>

#include "raster.h"
#include "test.h"
#include "ui.h"
#include "wincall.h"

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

/* ---- 401 SUBMIT-BATCH through the window call ---- */

#define BLOCK 64u
#define BATCH 512u
#define AREA_W 16
#define AREA_H 12
#define GREEN 0x0310u, 0x8010u /* the colour field of 16, 128, 16 */

typedef struct
{
    SxWinService *w;
    uint8_t bytes[BATCH + 65540u];
    SxWinNativeMemory native;
    SxWinMemory mem;
    uint32_t window;
    uint32_t area;
    SDL_Surface *on;
    SDL_Renderer *r;
} Drawer;

static int made_call(Drawer *d, uint16_t function, uint32_t size)
{
    SxWinWait wait;
    sx_win_put16(&d->bytes[BLOCK], function);
    sx_win_put16(&d->bytes[BLOCK + 2], 1);
    sx_win_put32(&d->bytes[BLOCK + 4], size);
    return sx_win_call(d->w, 5, &d->mem, BLOCK, &wait);
}

static void clear_block(Drawer *d)
{
    memset(&d->bytes[BLOCK], 0, SX_WIN_BLOCK_MAX);
}

static unsigned detail(const Drawer *d)
{
    return sx_win_get16(&d->bytes[BLOCK + SX_WB_DETAIL]);
}

static int make_area(Drawer *d, int w, int h)
{
    clear_block(d);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_CREATE_KIND], SX_WIN_DRAWING);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_CREATE_PARENT], d->window);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_CREATE_X], 10);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_CREATE_Y], 5);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_CREATE_W], (uint16_t)w);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_CREATE_H], (uint16_t)h);
    return made_call(d, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE);
}

/* A program with a window and a drawing area at 10, 5 of it, and a surface to draw on. */
static Drawer *drawer(int w, int h)
{
    Drawer *d = SDL_calloc(1, sizeof *d);
    d->w = sx_win_create();
    d->native.base = d->bytes;
    d->native.size = sizeof d->bytes;
    d->mem = sx_win_native_memory(&d->native);
    CHECK(sx_win_add_program(d->w, 5) == SX_WIN_OK);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_OPEN_W], 1100);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_OPEN_H], 1100);
    CHECK(made_call(d, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE) == SX_WIN_OK);
    d->window = sx_win_get32(&d->bytes[BLOCK + SX_WB_OPEN_HANDLE]);
    CHECK(make_area(d, w, h) == SX_WIN_OK);
    d->area = sx_win_get32(&d->bytes[BLOCK + SX_WB_CREATE_HANDLE]);
    d->on = SDL_CreateSurface(1100, 1100, SDL_PIXELFORMAT_RGBA32);
    d->r = SDL_CreateSoftwareRenderer(d->on);
    CHECK(d->on != NULL && d->r != NULL);
    return d;
}

static void drawer_end(Drawer *d)
{
    sx_win_destroy(d->w);
    SDL_DestroyRenderer(d->r);
    SDL_DestroySurface(d->on);
    SDL_free(d);
}

static int set_prop(Drawer *d, SxWinProperty number, uint32_t value)
{
    clear_block(d);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_PROP_HANDLE], d->area);
    sx_win_put16(&d->bytes[BLOCK + SX_WB_PROP_NUMBER], (uint16_t)number);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_PROP_VALUE], value);
    return made_call(d, SX_WIN_SET_PROPERTY, SX_WB_PROP_SIZE);
}

static int submit_at(Drawer *d, uint32_t area, uint32_t address, uint32_t length)
{
    clear_block(d);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_BATCH_AREA], area);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_BATCH_ADDRESS], address);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_BATCH_LENGTH], length);
    return made_call(d, SX_WIN_SUBMIT_BATCH, SX_WB_BATCH_SIZE);
}

static int submit(Drawer *d, const uint16_t *words, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        sx_win_put16(&d->bytes[BATCH + 2 * i], words[i]);
    }
    return submit_at(d, d->area, BATCH, (uint32_t)(2 * n));
}
#define SUBMIT(d, words) submit((d), (words), sizeof(words) / sizeof(words)[0])

static uint32_t rgb_at(Drawer *d, int x, int y)
{
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    CHECK(SDL_ReadSurfacePixel(d->on, x, y, &r, &g, &b, NULL));
    return ((uint32_t)r << 16u) | ((uint32_t)g << 8u) | b;
}

static void show(Drawer *d)
{
    sx_win_draw(d->r, d->w, d->window, (SxRect){0, 0, 1100, 1100});
    (void)SDL_FlushRenderer(d->r);
}

/* The area on the screen against rows of '#' (ink) and '.' (the window's background). */
static void shows(const char *name, Drawer *d, uint32_t ink, const char *const rows[AREA_H])
{
    const SxColour back = sx_ui_default_theme()->background;
    const uint32_t none = ((uint32_t)back.r << 16u) | ((uint32_t)back.g << 8u) | back.b;
    show(d);
    for (int y = 0; y < AREA_H; y++)
    {
        for (int x = 0; x < AREA_W; x++)
        {
            const uint32_t got = rgb_at(d, 10 + x, 5 + y);
            if (got != ((rows[y][x] == '#') ? ink : none))
            {
                printf("%s: %d,%d is %06X\n", name, x, y, (unsigned)got);
                CHECK(false);
            }
        }
    }
}

static const char *const EMPTY[AREA_H] = {
    "................", "................", "................", "................",
    "................", "................", "................", "................",
    "................", "................", "................", "................"};

static void test_records(void)
{
    static const uint16_t FIRST[] = {
        1, 1, 2, 0,                                      /* pixels, 16.16 */
        7, 8, GREEN,
        1, 12, 1, 0, 1, 0,                               /* move 1,1 */
        2, 12, 4, 0x8000, 0, 0x8000,                     /* line 4.5,0.5: pixel 5,1 */
        5, 32, 3, 0, 0, 0, 3, 0, 3, 0, 3, 0, 0, 0, 6, 0, /* fill 0,3 3,3 0,6 */
        4, 16, 1, 0, 11, 0, 5, 0,                        /* marker 11,5 */
        8, 8, 2, 0,                                      /* dashed */
        1, 12, 0, 0, 10, 0};                             /* move 0,10 */
    static const uint16_t SECOND[] = {1, 1, 2, 0, 2, 12, 15, 0, 10, 0}; /* line 15,10 */
    Drawer *d = drawer(AREA_W, AREA_H);
    shows("empty", d, 0, EMPTY);
    CHECK(SUBMIT(d, FIRST) == SX_WIN_OK);
    show(d); /* the second batch is played onto the picture that is there */
    CHECK(SUBMIT(d, SECOND) == SX_WIN_OK);
    static const char *const ROWS[AREA_H] = {
        "................", ".#####..........", "........#..#..#.", "####.....#.#.#..",
        "###.......###...", "##......#######.", "#.........###...", ".........#.#.#..",
        "........#..#..#.", "................", "####....####....", "................"};
    shows("records", d, 0x108010, ROWS);
    CHECK(set_prop(d, SX_WIN_PROP_VISIBLE, 0) == SX_WIN_OK);
    shows("hidden", d, 0, EMPTY);
    CHECK(set_prop(d, SX_WIN_PROP_VISIBLE, 1) == SX_WIN_OK);
    sx_win_forget_renderer(d->w);
    shows("shown again", d, 0x108010, ROWS);
    drawer_end(d);
}

/* Coordinates of 0 to 1, y upwards; a new size draws it anew; polyline and hollow area. */
static void test_unit_square(void)
{
    static const uint16_t LINE[] = {1, 2, 1, 0, 7, 8, GREEN, 3, 16, 2, 0, 0, 0, 0x4000, 0x4000};
    Drawer *d = drawer(AREA_W, AREA_H);
    CHECK(SUBMIT(d, LINE) == SX_WIN_OK);
    static const char *const BIG[AREA_H] = {
        "...........#....", "..........#.....", ".........#......", "........#.......",
        ".......#........", "......#.........", ".....#..........", "....#...........",
        "...#............", "..#.............", ".#..............", "#..............."};
    shows("unit square", d, 0x108010, BIG);
    CHECK(set_prop(d, SX_WIN_PROP_W, 4) == SX_WIN_OK);
    CHECK(set_prop(d, SX_WIN_PROP_H, 5) == SX_WIN_OK);
    /* hollow, the corners 0,1 to the last pixel 6,-2: its slanting edge is half a pixel up a column */
    static const uint16_t MORE[] = {1, 2, 1, 0, 9, 8, 0, 0, 5, 20, 3, 0,
                                    0, 0x4000, 0x7FFF, 0x4000, 0x7FFF, 0x7FFF};
    CHECK(SUBMIT(d, MORE) == SX_WIN_OK);
    static const char *const SMALL[AREA_H] = {
        ".##.............", "####............", "..#.............", ".#..............",
        "#...............", "................", "................", "................",
        "................", "................", "................", "................"};
    shows("small", d, 0x108010, SMALL);
    drawer_end(d);
}

/* Clip rectangle and colour stay over a batch and over CLEAR; the rest of the batch with CLEAR
 * is drawn. The text colour is the colour until one is set. */
static void test_state(void)
{
    static const uint16_t SET[] = {1, 1, 2, 0, 10, 20, 5, 0, 8, 0, 2, 0, 1, 0, /* clip 5,8 2,1 */
                                   1, 12, 0, 0, 0, 0};
    static const uint16_t LINE[] = {1, 1, 2, 0, 2, 12, 11, 0, 11, 0};
    static const uint16_t CLEAR[] = {1, 1, 2, 0, 2, 12, 11, 0, 0, 0, 11, 4, 3, 16 + 8, 2, 0,
                                     0, 0, 2, 0, 15, 0, 2, 0};
    Drawer *d = drawer(AREA_W, AREA_H);
    CHECK(set_prop(d, SX_WIN_PROP_TEXT_COLOUR, 0x03FF0000u) == SX_WIN_OK);
    CHECK(SUBMIT(d, SET) == SX_WIN_OK && SUBMIT(d, LINE) == SX_WIN_OK);
    static const char *const DIAGONAL[AREA_H] = {
        "................", "................", "..#.............", "...#............",
        "....#...........", ".....#..........", "................", "................",
        "................", "................", "................", "................"};
    shows("clip", d, 0xFF0000, DIAGONAL);
    CHECK(set_prop(d, SX_WIN_PROP_TEXT_COLOUR, 0x0300FF00u) == SX_WIN_OK);
    shows("new text colour", d, 0x00FF00, DIAGONAL);
    CHECK(SUBMIT(d, CLEAR) == SX_WIN_OK);
    static const char *const AFTER[AREA_H] = {
        "................", "................", "..####..........", "................",
        "................", "................", "................", "................",
        "................", "................", "................", "................"};
    shows("clear", d, 0x00FF00, AFTER);
    /* the position is still what the line before CLEAR left: 11,0 - outside the clip */
    static const uint16_t BACK[] = {1, 1, 2, 0, 10, 20, 0, 0, 0, 0, 15, 0, 15, 0,
                                    2, 12, 11, 0, 3, 0};
    CHECK(SUBMIT(d, BACK) == SX_WIN_OK);
    static const char *const DOWN[AREA_H] = {
        "...........#....", "...........#....", "..####.....#....", "...........#....",
        "................", "................", "................", "................",
        "................", "................", "................", "................"};
    shows("position", d, 0x00FF00, DOWN);
    drawer_end(d);
}

/* '-' of SDL's font: the six left pixels of its fourth row, each two by two. */
static void test_text(void)
{
    static const uint16_t TEXT[] = {1, 1, 2, 0, 7, 8, GREEN, 6, 20, 0, 0, 1, 0, 1, 0, 0x2D00, 0};
    Drawer *d = drawer(AREA_W, AREA_H);
    CHECK(SUBMIT(d, TEXT) == SX_WIN_OK);
    static const char *const ROWS[AREA_H] = {
        "................", "................", "................", "................",
        "................", "................", "................", "############....",
        "############....", "................", "................", "................"};
    shows("text", d, 0x108010, ROWS);
    drawer_end(d);
}

/* A batch that is refused draws nothing, the good record before the fault neither. */
static void test_refused(void)
{
    static const struct
    {
        int status;
        unsigned at;
        uint16_t words[16]; /* after the good record */
        size_t n;
    } CASES[] = {
        {SX_WIN_BAD_ARGUMENT, 32, {0, 4}, 2},                  /* opcodes 0, 12, 100 octal */
        {SX_WIN_BAD_ARGUMENT, 32, {12, 4}, 2},
        {SX_WIN_BAD_ARGUMENT, 32, {64, 4}, 2},
        {SX_WIN_BAD_ARGUMENT, 34, {11, 0}, 2},                 /* lengths */
        {SX_WIN_BAD_ARGUMENT, 34, {11, 8, 0, 0}, 4},
        {SX_WIN_BAD_ARGUMENT, 34, {1, 8, 0, 0}, 4},            /* form 1's MOVE */
        {SX_WIN_BAD_ARGUMENT, 34, {1, 12, 0, 0}, 4},           /* runs over the end */
        {SX_WIN_BAD_ARGUMENT, 32, {11}, 1},                    /* half a record's head */
        {SX_WIN_BAD_ARGUMENT, 34, {3, 4}, 2},                  /* no count */
        {SX_WIN_BAD_ARGUMENT, 36, {3, 8, 0, 0}, 4},            /* counts */
        {SX_WIN_BAD_ARGUMENT, 36, {5, 8, 0x8000, 0}, 4},
        {SX_WIN_BAD_ARGUMENT, 34, {4, 24, 1, 0, 0, 0, 0, 0}, 8},
        {SX_WIN_RESERVED_NOT_ZERO, 38, {4, 16, 1, 9, 0, 0, 0, 0}, 8},
        {SX_WIN_BAD_ARGUMENT, 44, {6, 16, 0, 0, 0, 0, 0, 0}, 8}, /* text of 0, a control, filling */
        {SX_WIN_BAD_ARGUMENT, 49, {6, 20, 0, 0, 0, 0, 2, 0, 0x4107, 0}, 10},
        {SX_WIN_RESERVED_NOT_ZERO, 50, {6, 20, 0, 0, 0, 0, 2, 0, 0x4142, 0x4300}, 10},
        {SX_WIN_RESERVED_NOT_ZERO, 46, {6, 20, 0, 0, 0, 0, 2, 1, 0x4142, 0}, 10},
        {SX_WIN_BAD_ARGUMENT, 36, {7, 8, 0x0200, 1}, 4},       /* a GKS index; no role 10 */
        {SX_WIN_BAD_ARGUMENT, 36, {7, 8, 0x0100, 10}, 4},
        {SX_WIN_BAD_ARGUMENT, 36, {8, 8, 0, 0}, 4},            /* styles */
        {SX_WIN_BAD_ARGUMENT, 36, {8, 8, 5, 0}, 4},
        {SX_WIN_RESERVED_NOT_ZERO, 38, {8, 8, 1, 1}, 4},
        {SX_WIN_BAD_ARGUMENT, 36, {9, 8, 2, 0}, 4},
        {SX_WIN_BAD_ARGUMENT, 34, {10, 16, 0, 0, 0, 0, 0, 0}, 8},
    };
    Drawer *d = drawer(AREA_W, AREA_H);
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++)
    {
        uint16_t words[40] = {1, 1, 2, 0, 5, 24, 2, 0, 0, 0, 0, 0, 9, 0, 9, 0};
        memcpy(words + 16, CASES[i].words, sizeof CASES[i].words);
        const int st = submit(d, words, 16 + CASES[i].n);
        if (st != CASES[i].status || detail(d) != CASES[i].at)
        {
            printf("case %d: %d at %u\n", (int)i, st, detail(d));
            CHECK(false);
        }
    }
    shows("refused", d, 0, EMPTY);
    drawer_end(d);
}

static void test_batch_header(void)
{
    static const uint16_t HEADS[][4] = {{2, 1, 2, 0}, {1, 0, 2, 0}, {1, 3, 2, 0}, {1, 2, 0, 0},
                                        {1, 2, 3, 0}, {1, 1, 1, 0}, {1, 1, 2, 1}};
    static const unsigned AT[] = {0, 2, 2, 4, 4, 4, 6};
    Drawer *d = drawer(AREA_W, AREA_H);
    for (size_t i = 0; i < sizeof AT / sizeof AT[0]; i++)
    {
        CHECK(submit(d, HEADS[i], 4) == ((i == 0)   ? SX_WIN_BAD_VERSION
                                         : (i == 6) ? SX_WIN_RESERVED_NOT_ZERO
                                                    : SX_WIN_BAD_ARGUMENT));
        CHECK(detail(d) == AT[i]);
    }
    static const uint16_t GOOD[] = {1, 1, 2, 0};
    CHECK(SUBMIT(d, GOOD) == SX_WIN_OK); /* no record */
    CHECK(submit_at(d, d->window, BATCH, 8) == SX_WIN_WRONG_KIND && detail(d) == 16);
    CHECK(submit_at(d, 1, BATCH, 8) == SX_WIN_NO_SUCH_HANDLE && detail(d) == 16);
    CHECK(submit_at(d, d->area, sizeof d->bytes - 4, 8) == SX_WIN_BAD_ADDRESS && detail(d) == 20);
    CHECK(submit_at(d, d->area, BATCH, 4) == SX_WIN_BAD_SIZE && detail(d) == 24);
    CHECK(submit_at(d, d->area, BATCH, 65536) == SX_WIN_TOO_MANY && detail(d) == 32);
    /* 0.0 ; the area has no text and needs a size */
    CHECK(make_area(d, 0, 5) == SX_WIN_BAD_ARGUMENT && detail(d) == SX_WB_CREATE_W);
    for (int i = 1; i < SX_WIN_DRAWINGS_EACH; i++)
    {
        CHECK(make_area(d, 5, 5) == SX_WIN_OK);
    }
    CHECK(make_area(d, 5, 5) == SX_WIN_TOO_MANY && detail(d) == 0);
    drawer_end(d);
}

/* 1048576 bytes for one area: sixteen batches of 65532 and their heads fit, not one more;
 * CLEAR makes room. */
static void test_stored_limit(void)
{
    Drawer *d = drawer(AREA_W, AREA_H);
    uint8_t *b = &d->bytes[BATCH];
    memset(b, 0, 65532);
    static const uint16_t HEAD[] = {1, 1, 2, 0, 7, 8, GREEN};
    for (size_t i = 0; i < 8; i++)
    {
        sx_win_put16(b + 2 * i, HEAD[i]);
    }
    for (size_t at = 16; at < 65532; at += 4)
    {
        sx_win_put16(b + at, 7); /* colour records, two words of head and two of field */
        sx_win_put16(b + at + 2, 8);
        at += 4;
        sx_win_put32(b + at, 0x03108010u);
    }
    sx_win_put16(b + 65528, 11); /* a CLEAR last, in the first batch */
    sx_win_put16(b + 65530, 4);
    CHECK(submit_at(d, d->area, BATCH, 65532) == SX_WIN_OK); /* all of it goes with the CLEAR */
    sx_win_put16(b + 65528 - 8, 3);                          /* a polyline of one point instead */
    sx_win_put16(b + 65530 - 8, 16 - 4);
    CHECK(submit_at(d, d->area, BATCH, 65532) == SX_WIN_BAD_ARGUMENT); /* 12 is no such length */
    sx_win_put16(b + 65528 - 8, 7);
    sx_win_put16(b + 65530 - 8, 8);
    for (int i = 0; i < 16; i++)
    {
        CHECK(submit_at(d, d->area, BATCH, 65528) == SX_WIN_OK);
    }
    CHECK(submit_at(d, d->area, BATCH, 65528) == SX_WIN_TOO_MANY && detail(d) == 0);
    static const uint16_t CLEAR[] = {1, 1, 2, 0, 11, 4};
    CHECK(SUBMIT(d, CLEAR) == SX_WIN_OK);
    for (size_t i = 0; i < 8; i++)
    {
        sx_win_put16(b + 2 * i, HEAD[i]);
    }
    CHECK(submit_at(d, d->area, BATCH, 65528) == SX_WIN_OK);
    drawer_end(d);
}

/* Ten areas of a million pixels in two colours: eight of them fill a frame's work. */
static void test_heavy(void)
{
    Drawer *d = drawer(1000, 1000);
    uint16_t words[4 + 10 * 24] = {1, 1, 2, 0};
    for (size_t i = 0; i < 10; i++)
    {
        const uint16_t one[24] = {7, 8, 0x0300, (uint16_t)(i + 1), 5, 40, 4, 0,
                                  0, 0, 0, 0, 999, 0, 0, 0, 999, 0, 999, 0, 0, 0, 999, 0};
        memcpy(words + 4 + 24 * i, one, sizeof one);
    }
    CHECK(SUBMIT(d, words) == SX_WIN_OK);
    show(d);
    CHECK(rgb_at(d, 10, 5) == 8 && rgb_at(d, 1009, 1004) == 8);
    show(d);
    CHECK(rgb_at(d, 10, 5) == 10 && rgb_at(d, 1009, 1004) == 10);
    drawer_end(d);
}

/* A drawing area that is gone takes its picture with it; the handle is refused. */
static void test_gone(void)
{
    static const uint16_t LINE[] = {1, 2, 1, 0, 3, 16, 2, 0, 0, 0, 0x4000, 0x4000};
    Drawer *d = drawer(AREA_W, AREA_H);
    CHECK(SUBMIT(d, LINE) == SX_WIN_OK);
    show(d);
    clear_block(d);
    sx_win_put32(&d->bytes[BLOCK + SX_WB_DESTROY_HANDLE], d->area);
    CHECK(made_call(d, SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE) == SX_WIN_OK);
    sx_win_sweep_pictures(d->w);
    shows("gone", d, 0, EMPTY);
    CHECK(SUBMIT(d, LINE) == SX_WIN_NO_SUCH_HANDLE);
    drawer_end(d);
}

/* The raster keeps the rectangle its drawing changed; taking it starts again. */
static void test_changed_rect(void)
{
    SxRaster r = blank();
    SxRasterPoint a;
    SxRasterPoint b;
    CHECK(!sx_raster_take_changed(&r, &a, &b));
    line(&r, 1, 2, 5, 4, SX_RASTER_SOLID);
    CHECK(sx_raster_take_changed(&r, &a, &b));
    CHECK(a.x == 1 && a.y == 2 && b.x == 5 && b.y == 4);
    CHECK(!sx_raster_take_changed(&r, &a, &b));
    const SxRasterPoint tri[] = {{6, 6}, {7, 6}, {7, 7}};
    sx_raster_polygon(&r, tri, 3, INK);
    line(&r, 0, 0, 0, 0, SX_RASTER_SOLID);
    CHECK(sx_raster_take_changed(&r, &a, &b));
    CHECK(a.x == 0 && a.y == 0 && b.x == 7 && b.y == 7);
    r = blank();
    sx_raster_clip(&r, (SxRasterPoint){2, 2}, (SxRasterPoint){3, 3});
    line(&r, 0, 0, 7, 7, SX_RASTER_SOLID); /* only what the clip lets through is changed */
    CHECK(sx_raster_take_changed(&r, &a, &b));
    CHECK(a.x == 2 && a.y == 2 && b.x == 3 && b.y == 3);
}

/* The texture gets all of a picture the first time, then only the changed rectangle; a
 * replay (new serial: CLEAR) sends all of it again. */
static void test_upload_rect(void)
{
    static const uint16_t FIRST[] = {1, 1, 2, 0, 1, 12, 1, 0, 1, 0, 2, 12, 4, 0x8000, 0, 0x8000};
    static const uint16_t SECOND[] = {1, 1, 2, 0, 1, 12, 3, 0, 9, 0, 2, 12, 6, 0, 10, 0};
    Drawer *d = drawer(AREA_W, AREA_H);
    SDL_Rect u;
    CHECK(SUBMIT(d, FIRST) == SX_WIN_OK);
    show(d);
    CHECK(sx_win_picture_upload(d->w, d->area, &u));
    CHECK(u.x == 0 && u.y == 0 && u.w == AREA_W && u.h == AREA_H);
    CHECK(SUBMIT(d, SECOND) == SX_WIN_OK); /* line 3,9 to 6,10 */
    show(d);
    CHECK(sx_win_picture_upload(d->w, d->area, &u));
    printf("upload_rect: %d,%d %dx%d\n", u.x, u.y, u.w, u.h);
    CHECK(u.x == 3 && u.y == 9 && u.w == 4 && u.h == 2);
    sx_win_forget_renderer(d->w); /* a new texture has nothing: all again */
    show(d);
    CHECK(sx_win_picture_upload(d->w, d->area, &u));
    CHECK(u.x == 0 && u.y == 0 && u.w == AREA_W && u.h == AREA_H);
    drawer_end(d);
}

static int s_wakes;

static void count_wake(void *context)
{
    (void)context;
    s_wakes++;
}

/* A batch wakes the desktop loop, once until the loop says it has made its round. */
static void test_batch_wakes(void)
{
    static const uint16_t LINE[] = {1, 1, 2, 0, 2, 12, 4, 0, 4, 0};
    Drawer *d = drawer(AREA_W, AREA_H);
    s_wakes = 0;
    sx_win_set_wake(d->w, count_wake, NULL);
    CHECK(SUBMIT(d, LINE) == SX_WIN_OK);
    CHECK(s_wakes == 1);
    CHECK(SUBMIT(d, LINE) == SX_WIN_OK);
    CHECK(s_wakes == 1); /* the loop has not made its round yet */
    sx_win_woken(d->w);
    CHECK(SUBMIT(d, LINE) == SX_WIN_OK);
    CHECK(s_wakes == 2);
    sx_win_woken(d->w);
    clear_block(d);
    CHECK(made_call(d, SX_WIN_QUERY, SX_WB_QUERY_SIZE) == SX_WIN_OK);
    CHECK(s_wakes == 2); /* a call that only reads wakes nothing */
    drawer_end(d);
}

const TestCase draw_tests[] = {
    {"draw_lines", test_lines},
    {"draw_dashes", test_dashes},
    {"draw_clip", test_clip},
    {"draw_polygons", test_polygons},
    {"draw_core_text", test_core_text},
    {"draw_records", test_records},
    {"draw_unit_square", test_unit_square},
    {"draw_state", test_state},
    {"draw_text", test_text},
    {"draw_refused", test_refused},
    {"draw_batch_header", test_batch_header},
    {"draw_stored_limit", test_stored_limit},
    {"draw_heavy", test_heavy},
    {"draw_gone", test_gone},
    {"draw_changed_rect", test_changed_rect},
    {"draw_upload_rect", test_upload_rect},
    {"draw_batch_wakes", test_batch_wakes},
    {NULL, NULL},
};
