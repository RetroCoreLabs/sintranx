/*
 * drawdemo.c - a native demo program that draws (see drawdemo.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "drawdemo.h"

#include <string.h>

#include "gfx.h"
#include "wincalls.h"

#define BATCH_AT   SX_CALLS_MEMORY
#define BATCH_ROOM 1024u
#define RGB(v)     (SX_WIN_COLOUR_RGB | (uint32_t)(v))

typedef struct
{
    SxCalls calls;
    SxGfxBatch batch;
} DrawDemo;

static int make_call(void *context, uint32_t block)
{
    const SxCalls *c = context;
    return sx_win_mon175(c->w, c->number, c->mem, block);
}

static int put_text(SxGfxBatch *b, double x, double y, const char *text)
{
    return sx_gfx_text(b, (SxGfxPoint){x, y}, (const uint8_t *)text, strlen(text));
}

/* Four line styles, then a curve of a parabola with a marker at each point. */
static int draw_lines(SxGfxBatch *b)
{
    SxGfxPoint curve[9];
    int st = sx_gfx_colour(b, RGB(0xF0C040));
    for (int style = 1; style <= 4 && st == 0; style++)
    {
        const double y = 0.95 - (0.05 * style);
        st = sx_gfx_line_style(b, style);
        st = (st == 0) ? sx_gfx_move(b, 0.05, y) : st;
        st = (st == 0) ? sx_gfx_line(b, 0.45, y) : st;
    }
    for (int i = 0; i < 9; i++)
    {
        const double x = (i / 4.0) - 1.0;
        curve[i] = (SxGfxPoint){0.25 + (0.2 * x), 0.15 + (0.4 * x * x)};
    }
    st = (st == 0) ? sx_gfx_line_style(b, 1) : st;
    st = (st == 0) ? sx_gfx_colour(b, RGB(0x60C0F0)) : st;
    st = (st == 0) ? sx_gfx_polyline(b, 9, curve) : st;
    st = (st == 0) ? sx_gfx_colour(b, RGB(0xFFFFFF)) : st;
    return (st == 0) ? sx_gfx_polymarker(b, 9, curve) : st;
}

/* A filled star (its middle is a hole: even-odd), a hollow triangle, bars cut by a clip. */
static int draw_areas(SxGfxBatch *b)
{
    static const SxGfxPoint STAR[] = {
        {0.75, 0.95}, {0.87, 0.6}, {0.56, 0.82}, {0.94, 0.82}, {0.63, 0.6}};
    static const SxGfxPoint TRIANGLE[] = {{0.55, 0.35}, {0.95, 0.35}, {0.75, 0.55}};
    int st = sx_gfx_colour(b, RGB(0xD04040));
    st = (st == 0) ? sx_gfx_fill_area(b, 5, STAR) : st;
    st = (st == 0) ? sx_gfx_colour(b, RGB(0x40D060)) : st;
    st = (st == 0) ? sx_gfx_fill_style(b, 0) : st;
    st = (st == 0) ? sx_gfx_fill_area(b, 3, TRIANGLE) : st;
    st = (st == 0) ? sx_gfx_fill_style(b, 1) : st;
    st = (st == 0) ? sx_gfx_clip(b, (SxGfxPoint){0.55, 0.15}, (SxGfxPoint){0.95, 0.3}) : st;
    for (int i = 0; i < 4 && st == 0; i++)
    {
        const double x = 0.55 + (0.1 * i);
        const double top = 0.2 + (0.06 * i);
        const SxGfxPoint bar[] = {{x, 0.0}, {x + 0.08, 0.0}, {x + 0.08, top}, {x, top}};
        st = sx_gfx_colour(b, RGB(0x8060F0 + (0x100000 * i)));
        st = (st == 0) ? sx_gfx_fill_area(b, 4, bar) : st;
    }
    st = (st == 0) ? sx_gfx_clip(b, (SxGfxPoint){0.0, 0.0}, (SxGfxPoint){1.0, 1.0}) : st;
    st = (st == 0) ? sx_gfx_colour(b, RGB(0xE0E0E0)) : st;
    st = (st == 0) ? put_text(b, 0.05, 0.08, "Lines, areas, markers") : st;
    return (st == 0) ? sx_gfx_batch_send(b) : st;
}

static void demo_run(void *program, SxProgram *p)
{
    DrawDemo *d = program;
    SxCalls *c = &d->calls;
    c->w = sx_procs_win(p->procs);
    c->number = p->number;
    c->mem = sx_proc_memory(p->procs, p->number, &c->memory);
    const uint32_t window =
        sx_calls_open(c, SX_DRAWDEMO_W, SX_DRAWDEMO_H,
                      SX_WIN_FLAG_RESIZABLE | SX_WIN_FLAG_MAXIMISE | SX_WIN_FLAG_MINIMISE,
                      "Drawing demo (MON 175B)");
    const uint32_t area = sx_calls_create(c, SX_WIN_DRAWING, window,
                                          (SxRect){0, 0, SX_DRAWDEMO_W, SX_DRAWDEMO_H}, "");
    d->batch = (SxGfxBatch){.call = make_call, .context = c, .bytes = c->memory + BATCH_AT,
                            .address = BATCH_AT, .room = BATCH_ROOM};
    if (sx_gfx_batch_begin(&d->batch, area, SX_GFX_SPACE_NDC, SX_GFX_FORM_16) != 0 ||
        draw_lines(&d->batch) != 0 || draw_areas(&d->batch) != 0)
    {
        return; /* refused; what was made is released with the program */
    }
    SxCallsEvent e;
    while (sx_calls_wait(c, &e) && e.kind != SX_WIN_EV_CLOSE)
    {
        if (e.kind == SX_WIN_EV_RESIZE)
        {
            (void)sx_calls_set(c, area, SX_WIN_PROP_W, e.x); /* refused: the size stays */
            (void)sx_calls_set(c, area, SX_WIN_PROP_H, e.y);
        }
    }
}

static void *demo_create(SxProgram *p, void *host)
{
    (void)p;
    (void)host;
    return SDL_calloc(1, sizeof(DrawDemo));
}

const SxNativeProgram *sx_drawdemo_program(void)
{
    static const SxNativeProgram ROW = {.name = "Drawing demo",
                                        .what = "native program, MON 175B",
                                        .memory_size = BATCH_AT + BATCH_ROOM,
                                        .most = 8,
                                        .create = demo_create,
                                        .run = demo_run,
                                        .destroy = SDL_free};
    return &ROW;
}
