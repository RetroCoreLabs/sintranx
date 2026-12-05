/*
 * gfx_measure.c - the six measurements of docs/analysis-graphics-architecture.md section 6.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Runs with no display: SDL's software renderer draws into a surface. Every number is printed
 * with what was timed; the doc names the machine and the date. What this tool does NOT time:
 * an emulated program's own MON call path (the nd100x / nd500x glue queueing the call), only
 * the kernel thread crossing (sx_kernel_call) that every such call ends in; and a GPU renderer,
 * as SDL's software renderer turns an upload into a memory copy.
 *
 *   build/gfx_measure            all six
 *   build/gfx_measure 3          only measurement 3
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "drawing.h"
#include "kernel.h"
#include "picture.h"
#include "wincall.h"

#define BLOCK   64u
#define BATCH   1024u
#define OWNER   5u
#define MEMSIZE (BATCH + SX_BATCH_MAX + 16u)

static double ms_of(Uint64 ns)
{
    return (double)ns / 1e6;
}

/* ---- 1. the kernel crossing ---- */

typedef struct
{
    uint8_t *sink;
    size_t at;
    const uint8_t *from;
    size_t n;
} Bytes;

static int nothing(void *arg)
{
    (void)arg;
    return 0;
}

/* What a byte output call does at the far side, at least: put the bytes somewhere. */
static int put_bytes(void *arg)
{
    Bytes *b = arg;
    memcpy(b->sink + b->at, b->from, b->n);
    b->at += b->n;
    return 0;
}

static void measure_crossing(void)
{
    SxKernel *k = sx_kernel_start();
    if (k == NULL)
    {
        printf("1: no kernel thread\n");
        return;
    }
    enum
    {
        CALLS = 200000,
        VECTORS = 10000,
        VECTOR_BYTES = 5 /* a Tektronix vector: GS and its four address bytes */
    };
    Uint64 t0 = SDL_GetTicksNS();
    for (int i = 0; i < CALLS; i++)
    {
        (void)sx_kernel_call(k, nothing, NULL, NULL);
    }
    const Uint64 empty = SDL_GetTicksNS() - t0;
    printf("1: one crossing (sx_kernel_call of an empty function), %d calls: %.0f ns each\n",
           CALLS, (double)empty / CALLS);
    static uint8_t text[VECTORS * VECTOR_BYTES];
    static uint8_t sink[VECTORS * VECTOR_BYTES];
    for (size_t i = 0; i < sizeof text; i++)
    {
        text[i] = (uint8_t)(0x20u + (i % 64u));
    }
    Bytes b = {sink, 0, NULL, 1};
    t0 = SDL_GetTicksNS();
    for (size_t i = 0; i < sizeof text; i++)
    {
        b.from = &text[i];
        (void)sx_kernel_call(k, put_bytes, &b, NULL);
    }
    const Uint64 by_byte = SDL_GetTicksNS() - t0;
    b.at = 0;
    b.n = VECTOR_BYTES;
    t0 = SDL_GetTicksNS();
    for (size_t i = 0; i < VECTORS; i++)
    {
        b.from = &text[i * VECTOR_BYTES];
        (void)sx_kernel_call(k, put_bytes, &b, NULL);
    }
    const Uint64 by_vector = SDL_GetTicksNS() - t0;
    b.at = 0;
    b.n = sizeof text;
    b.from = text;
    t0 = SDL_GetTicksNS();
    (void)sx_kernel_call(k, put_bytes, &b, NULL);
    const Uint64 at_once = SDL_GetTicksNS() - t0;
    printf("1: %d vectors of %d bytes: one byte a call (%zu calls) %.2f ms; one vector a call "
           "(%d calls) %.2f ms; all in one call %.3f ms\n",
           VECTORS, VECTOR_BYTES, sizeof text, ms_of(by_byte), VECTORS, ms_of(by_vector),
           ms_of(at_once));
    sx_kernel_stop(k);
}

/* ---- a program of the window service with one drawing area ---- */

typedef struct
{
    SxWinService *w;
    uint8_t *bytes;
    SxWinNativeMemory native;
    SxWinMemory mem;
    uint32_t window;
    uint32_t area;
    size_t batch_len;
} Prog;

static int call(Prog *p, uint16_t function, uint32_t size)
{
    SxWinWait wait;
    sx_win_put16(&p->bytes[BLOCK], function);
    sx_win_put16(&p->bytes[BLOCK + 2], 1);
    sx_win_put32(&p->bytes[BLOCK + 4], size);
    return sx_win_call(p->w, OWNER, &p->mem, BLOCK, &wait);
}

static void clear_block(Prog *p)
{
    memset(&p->bytes[BLOCK], 0, SX_WIN_BLOCK_MAX);
}

/* A batch at BATCH of `lines` lines in pixels, 16.16, CLEAR first when clear: lines from
 * (i*7 mod w, 0) to (w-1 - i*5 mod w, h-1). Returns its length. */
static size_t make_batch(uint8_t *at, size_t lines, int w, int h, bool clear, unsigned seed)
{
    size_t n = 0;
    const uint16_t head[] = {1, 1, 2, 0};
    for (size_t i = 0; i < 4; i++, n += 2)
    {
        sx_win_put16(at + n, head[i]);
    }
    if (clear)
    {
        sx_win_put16(at + n, SX_DRAW_CLEAR);
        sx_win_put16(at + n + 2, 4);
        n += 4;
    }
    for (size_t i = 0; i < lines && n + 24 <= SX_BATCH_MAX; i++)
    {
        const unsigned s = seed + (unsigned)i;
        sx_win_put16(at + n, SX_DRAW_MOVE);
        sx_win_put16(at + n + 2, 12);
        sx_win_put32(at + n + 4, (uint32_t)((s * 7u) % (unsigned)w) << 16u);
        sx_win_put32(at + n + 8, 0);
        sx_win_put16(at + n + 12, SX_DRAW_LINE);
        sx_win_put16(at + n + 14, 12);
        sx_win_put32(at + n + 16, (uint32_t)((unsigned)w - 1u - ((s * 5u) % (unsigned)w)) << 16u);
        sx_win_put32(at + n + 20, (uint32_t)(h - 1) << 16u);
        n += 24;
    }
    return n;
}

static bool prog_open(Prog *p, int w, int h)
{
    memset(p, 0, sizeof *p);
    p->bytes = SDL_calloc(1, MEMSIZE);
    p->w = sx_win_create();
    if (p->bytes == NULL || p->w == NULL)
    {
        return false;
    }
    p->native.base = p->bytes;
    p->native.size = MEMSIZE;
    p->mem = sx_win_native_memory(&p->native);
    sx_win_set_screen(p->w, 4096, 4096);
    if (sx_win_add_program(p->w, OWNER) != SX_WIN_OK)
    {
        return false;
    }
    clear_block(p);
    sx_win_put16(&p->bytes[BLOCK + SX_WB_OPEN_W], (uint16_t)(w + 20));
    sx_win_put16(&p->bytes[BLOCK + SX_WB_OPEN_H], (uint16_t)(h + 20));
    if (call(p, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE) != SX_WIN_OK)
    {
        printf("open window refused, detail %u\n", sx_win_get16(&p->bytes[BLOCK + SX_WB_DETAIL]));
        return false;
    }
    p->window = sx_win_get32(&p->bytes[BLOCK + SX_WB_OPEN_HANDLE]);
    clear_block(p);
    sx_win_put16(&p->bytes[BLOCK + SX_WB_CREATE_KIND], SX_WIN_DRAWING);
    sx_win_put32(&p->bytes[BLOCK + SX_WB_CREATE_PARENT], p->window);
    sx_win_put16(&p->bytes[BLOCK + SX_WB_CREATE_W], (uint16_t)w);
    sx_win_put16(&p->bytes[BLOCK + SX_WB_CREATE_H], (uint16_t)h);
    if (call(p, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE) != SX_WIN_OK)
    {
        printf("drawing area refused, detail %u\n", sx_win_get16(&p->bytes[BLOCK + SX_WB_DETAIL]));
        return false;
    }
    p->area = sx_win_get32(&p->bytes[BLOCK + SX_WB_CREATE_HANDLE]);
    return true;
}

static void prog_close(Prog *p)
{
    sx_win_destroy(p->w);
    SDL_free(p->bytes);
}

static int submit(Prog *p)
{
    clear_block(p);
    sx_win_put32(&p->bytes[BLOCK + SX_WB_BATCH_AREA], p->area);
    sx_win_put32(&p->bytes[BLOCK + SX_WB_BATCH_ADDRESS], BATCH);
    sx_win_put32(&p->bytes[BLOCK + SX_WB_BATCH_LENGTH], (uint32_t)p->batch_len);
    return call(p, SX_WIN_SUBMIT_BATCH, SX_WB_BATCH_SIZE);
}

/* ---- 2. 175B throughput with 64 KB batches ---- */

typedef struct
{
    Prog *p;
    Uint64 inside; /* time on the kernel thread */
    int status;
} Submit;

static int submit_on_kernel(void *arg)
{
    Submit *s = arg;
    const Uint64 t0 = SDL_GetTicksNS();
    s->status = submit(s->p);
    s->inside += SDL_GetTicksNS() - t0;
    return 0;
}

static void measure_throughput(void)
{
    Prog p;
    SxKernel *k = sx_kernel_start();
    if (k == NULL || !prog_open(&p, 512, 512))
    {
        printf("2: could not set up\n");
        return;
    }
    p.batch_len = make_batch(&p.bytes[BATCH], 100000, 512, 512, true, 1);
    enum
    {
        BATCHES = 2000
    };
    Submit s = {&p, 0, 0};
    const Uint64 t0 = SDL_GetTicksNS();
    for (int i = 0; i < BATCHES && s.status == SX_WIN_OK; i++)
    {
        (void)sx_kernel_call(k, submit_on_kernel, &s, NULL);
    }
    const Uint64 total = SDL_GetTicksNS() - t0;
    const double mb = (double)p.batch_len * BATCHES / 1e6;
    printf("2: %d batches of %zu bytes (CLEAR + %zu lines each), status %d: program waited "
           "%.1f ms in all (%.1f us a batch, %.0f MB/s); of that on the kernel thread %.1f ms "
           "(%.1f us a batch)\n",
           BATCHES, p.batch_len, (p.batch_len - 12) / 24, s.status, ms_of(total),
           (double)total / BATCHES / 1e3, mb / ((double)total / 1e9), ms_of(s.inside),
           (double)s.inside / BATCHES / 1e3);
    prog_close(&p);
    sx_kernel_stop(k);
}

/* ---- 3. and 5. the desktop's side of a picture ---- */

static uint32_t grey(uint32_t colour)
{
    (void)colour;
    return 0xFFC0C0C0u;
}

static void measure_frames(void)
{
    static const int SIZES[] = {256, 640, 1600};
    enum
    {
        FRAMES = 200,
        LINES_A_FRAME = 50
    };
    for (size_t z = 0; z < sizeof SIZES / sizeof SIZES[0]; z++)
    {
        const int side = SIZES[z];
        SDL_Surface *on = SDL_CreateSurface(side, side, SDL_PIXELFORMAT_ARGB8888);
        SDL_Renderer *r = (on != NULL) ? SDL_CreateSoftwareRenderer(on) : NULL;
        SxPictures *t = sx_pictures_create(grey);
        SxDrawing *d = sx_drawing_create();
        uint8_t *batch = SDL_malloc(SX_BATCH_MAX);
        if (r == NULL || t == NULL || d == NULL || batch == NULL)
        {
            printf("3: could not set up %d\n", side);
            return;
        }
        Uint64 play = 0;
        Uint64 draw = 0;
        Uint64 present = 0;
        for (int f = 0; f < FRAMES; f++)
        {
            /* a drawing that changes every frame: 50 new lines, CLEAR every 100 frames */
            const size_t n = make_batch(batch, LINES_A_FRAME, side, side, f % 100 == 0,
                                        (unsigned)f * 131u);
            uint16_t detail = 0;
            if (sx_drawing_check(batch, n, &detail) != SX_WIN_OK ||
                sx_drawing_add(d, batch, n) != SX_WIN_OK)
            {
                printf("3: batch refused at %u\n", detail);
                return;
            }
            SxPictureNew pn = {.handle = 1, .w = side, .h = side, .serial = d->serial,
                               .base = d->base};
            pn.from = sx_picture_from(t, &pn);
            pn.bytes = d->b + pn.from;
            pn.length = d->len - pn.from;
            Uint64 t0 = SDL_GetTicksNS();
            (void)sx_picture_update(t, &pn);
            Uint64 t1 = SDL_GetTicksNS();
            sx_picture_draw(t, 1, r, (SDL_Point){0, 0}, (SDL_Rect){0, 0, side, side});
            Uint64 t2 = SDL_GetTicksNS();
            SDL_RenderPresent(r);
            Uint64 t3 = SDL_GetTicksNS();
            play += t1 - t0;
            draw += t2 - t1;
            present += t3 - t2;
        }
        printf("3: %dx%d, %d frames of %d new lines: raster play %.3f ms, upload + copy to the "
               "screen %.3f ms, present %.3f ms a frame\n",
               side, side, FRAMES, LINES_A_FRAME, ms_of(play) / FRAMES, ms_of(draw) / FRAMES,
               ms_of(present) / FRAMES);
        SDL_free(batch);
        sx_drawing_destroy(d);
        sx_pictures_destroy(t);
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(on);
    }
}

static void measure_upload(void)
{
    static const int SIZES[] = {256, 640, 1600};
    enum
    {
        TIMES = 300,
        RECT = 64
    };
    for (size_t z = 0; z < sizeof SIZES / sizeof SIZES[0]; z++)
    {
        const int side = SIZES[z];
        SDL_Surface *on = SDL_CreateSurface(side, side, SDL_PIXELFORMAT_ARGB8888);
        SDL_Renderer *r = (on != NULL) ? SDL_CreateSoftwareRenderer(on) : NULL;
        SDL_Texture *tx = (r != NULL) ? SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888,
                                                          SDL_TEXTUREACCESS_STREAMING, side, side)
                                      : NULL;
        uint32_t *px = SDL_calloc((size_t)side * (size_t)side, 4);
        if (tx == NULL || px == NULL)
        {
            printf("5: could not set up %d\n", side);
            return;
        }
        Uint64 t0 = SDL_GetTicksNS();
        for (int i = 0; i < TIMES; i++)
        {
            px[i] = (uint32_t)i;
            (void)SDL_UpdateTexture(tx, NULL, px, side * 4);
        }
        const Uint64 full = SDL_GetTicksNS() - t0;
        const SDL_Rect rect = {side / 3, side / 3, RECT, RECT};
        t0 = SDL_GetTicksNS();
        for (int i = 0; i < TIMES; i++)
        {
            px[i] = (uint32_t)i;
            (void)SDL_UpdateTexture(tx, &rect, &px[(size_t)rect.y * (size_t)side + (size_t)rect.x],
                                    side * 4);
        }
        const Uint64 part = SDL_GetTicksNS() - t0;
        printf("5: %dx%d texture: full upload %.1f us, %dx%d rectangle %.1f us (%d times each)\n",
               side, side, (double)full / TIMES / 1e3, RECT, RECT, (double)part / TIMES / 1e3,
               TIMES);
        SDL_free(px);
        SDL_DestroyTexture(tx);
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(on);
    }
}

/* ---- 4. the delay from batch to the desktop's next round ---- */

typedef struct
{
    Prog *p;
    SDL_AtomicInt stop;
    SDL_AtomicInt sent; /* 1: a batch went in at sent_ns, the loop has not made a round since */
    Uint64 sent_ns;
    Uint32 event;
    int samples;
    double sum_ms;
    double max_ms;
} Delay;

static void push_wake(void *context)
{
    const Delay *dl = context;
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = dl->event;
    (void)SDL_PushEvent(&ev);
}

static int SDLCALL delay_program(void *arg)
{
    Delay *dl = arg;
    Uint64 r = 12345u;
    for (int i = 0; i < 40; i++)
    {
        r = r * 6364136223846793005u + 1442695040888963407u;
        SDL_Delay((Uint32)(20u + (r >> 33u) % 150u)); /* a program that draws now and then */
        dl->sent_ns = SDL_GetTicksNS();
        SDL_SetAtomicInt(&dl->sent, 1);
        (void)submit(dl->p);
    }
    SDL_SetAtomicInt(&dl->stop, 1);
    return 0;
}

/* The desktop loop's shape (main.c): wait for an event, at most 100 ms; woken; round. */
static void delay_run(Delay *dl, bool wake)
{
    sx_win_set_wake(dl->p->w, wake ? push_wake : NULL, dl);
    SDL_Thread *th = SDL_CreateThread(delay_program, "program", dl);
    while (SDL_GetAtomicInt(&dl->stop) == 0)
    {
        SDL_Event ev;
        if (SDL_WaitEventTimeout(&ev, 100))
        {
            while (SDL_PollEvent(&ev))
            {
            }
        }
        sx_win_woken(dl->p->w);
        if (SDL_CompareAndSwapAtomicInt(&dl->sent, 1, 0))
        {
            const double ms = ms_of(SDL_GetTicksNS() - dl->sent_ns);
            dl->samples++;
            dl->sum_ms += ms;
            dl->max_ms = (ms > dl->max_ms) ? ms : dl->max_ms;
        }
    }
    SDL_WaitThread(th, NULL);
}

static void measure_delay(void)
{
    for (int wake = 0; wake < 2; wake++)
    {
        Prog p;
        if (!prog_open(&p, 256, 256))
        {
            printf("4: could not set up\n");
            return;
        }
        p.batch_len = make_batch(&p.bytes[BATCH], 20, 256, 256, true, 3);
        Delay dl;
        memset(&dl, 0, sizeof dl);
        dl.p = &p;
        dl.event = SDL_RegisterEvents(1);
        delay_run(&dl, wake != 0);
        printf("4: %s: %d batches at random times, batch to the loop's next round: mean %.2f ms, "
               "most %.2f ms\n",
               wake ? "with the wake (after a)" : "without the wake (before a)", dl.samples,
               dl.sum_ms / (dl.samples > 0 ? dl.samples : 1), dl.max_ms);
        prog_close(&p);
    }
}

/* ---- 6. lock waiting on the desktop thread ---- */

typedef struct
{
    Prog *p;
    SDL_AtomicInt stop;
    unsigned long batches;
} Sender;

static int SDLCALL sender(void *arg)
{
    Sender *s = arg;
    while (SDL_GetAtomicInt(&s->stop) == 0)
    {
        (void)submit(s->p);
        s->batches++;
    }
    return 0;
}

static void lock_probe(SxWinService *w, Uint64 for_ns, double *mean_us, double *max_us,
                       unsigned long *n)
{
    Uint64 most = 0;
    Uint64 sum = 0;
    unsigned long count = 0;
    const Uint64 end = SDL_GetTicksNS() + for_ns;
    while (SDL_GetTicksNS() < end)
    {
        const Uint64 t0 = SDL_GetTicksNS();
        (void)sx_win_count(w); /* takes the service lock, as every desktop call does */
        const Uint64 dt = SDL_GetTicksNS() - t0;
        sum += dt;
        most = (dt > most) ? dt : most;
        count++;
        SDL_DelayNS(200000); /* a desktop asks a few thousand times a second, not non-stop */
    }
    *mean_us = (double)sum / (double)count / 1e3;
    *max_us = (double)most / 1e3;
    *n = count;
}

static void measure_lock(void)
{
    Prog p;
    if (!prog_open(&p, 512, 512))
    {
        printf("6: could not set up\n");
        return;
    }
    p.batch_len = make_batch(&p.bytes[BATCH], 100000, 512, 512, true, 7);
    double mean = 0;
    double most = 0;
    unsigned long n = 0;
    lock_probe(p.w, 1000000000u, &mean, &most, &n);
    printf("6: no program sending: taking the lock %.2f us mean, %.1f us most (%lu times)\n", mean,
           most, n);
    Sender s = {&p, {0}, 0};
    SDL_Thread *th = SDL_CreateThread(sender, "sender", &s);
    lock_probe(p.w, 2000000000u, &mean, &most, &n);
    SDL_SetAtomicInt(&s.stop, 1);
    SDL_WaitThread(th, NULL);
    printf("6: a program sending %zu-byte batches non-stop (%lu in 2 s): taking the lock %.2f us "
           "mean, %.1f us most (%lu times)\n",
           p.batch_len, s.batches, mean, most, n);
    prog_close(&p);
}

int main(int argc, char **argv)
{
    const int only = (argc > 1) ? atoi(argv[1]) : 0;
    if (!SDL_Init(SDL_INIT_EVENTS))
    {
        printf("SDL: %s\n", SDL_GetError());
        return 1;
    }
    if (only == 0 || only == 1)
    {
        measure_crossing();
    }
    if (only == 0 || only == 2)
    {
        measure_throughput();
    }
    if (only == 0 || only == 3)
    {
        measure_frames();
    }
    if (only == 0 || only == 4)
    {
        measure_delay();
    }
    if (only == 0 || only == 5)
    {
        measure_upload();
    }
    if (only == 0 || only == 6)
    {
        measure_lock();
    }
    SDL_Quit();
    return 0;
}
