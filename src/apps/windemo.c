/*
 * windemo.c - a native demo program that uses MON 175B (see windemo.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "windemo.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

/* The program's memory as the call sees it: the request block at 0, then its text. */
#define TEXT_AT   SX_WIN_BLOCK_MAX
#define TEXT_SIZE 64

struct SxWinDemo
{
    SxProcTable *procs;
    SxWinService *w;
    uint32_t number; /* its process record */
    SDL_Thread *thread;
    SDL_AtomicInt running;
    SDL_AtomicInt clicks;
    uint8_t *memory;        /* TEXT_AT + TEXT_SIZE bytes, the record's */
    const SxWinMemory *mem; /* access to it, the record's */
};

/* ---- one routine a call, so the program below reads like a list of calls ---- */

static void start(SxWinDemo *d, SxWinFunction f, uint32_t size)
{
    memset(d->memory, 0, SX_WIN_BLOCK_MAX);
    sx_win_put16(&d->memory[SX_WB_FUNCTION], (uint16_t)f);
    sx_win_put16(&d->memory[SX_WB_VERSION], SX_WIN_VERSION);
    sx_win_put32(&d->memory[SX_WB_SIZE], size);
}

static int call(SxWinDemo *d)
{
    return sx_win_mon175(d->w, d->number, d->mem, 0);
}

/* Put the text in the program's memory and its address and length in the block. */
static void put_text(SxWinDemo *d, size_t address_at, const char *text)
{
    const size_t n = strnlen(text, TEXT_SIZE);
    memcpy(&d->memory[TEXT_AT], text, n);
    sx_win_put32(&d->memory[address_at], TEXT_AT);
    sx_win_put16(&d->memory[address_at + 4], (uint16_t)n);
}

/* The window's handle, 0 when refused. */
static uint32_t open_window(SxWinDemo *d, int w, int h, uint16_t flags, const char *title)
{
    start(d, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE);
    sx_win_put16(&d->memory[SX_WB_OPEN_W], (uint16_t)w);
    sx_win_put16(&d->memory[SX_WB_OPEN_H], (uint16_t)h);
    sx_win_put16(&d->memory[SX_WB_OPEN_FLAGS], flags);
    put_text(d, SX_WB_OPEN_TITLE, title);
    return (call(d) == SX_WIN_OK) ? sx_win_get32(&d->memory[SX_WB_OPEN_HANDLE]) : 0;
}

/* The element's handle, 0 when refused. */
static uint32_t create(SxWinDemo *d, SxWinElementKind kind, uint32_t parent, int x, int y,
                       const char *text)
{
    start(d, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE);
    sx_win_put16(&d->memory[SX_WB_CREATE_KIND], (uint16_t)kind);
    sx_win_put32(&d->memory[SX_WB_CREATE_PARENT], parent);
    sx_win_put16(&d->memory[SX_WB_CREATE_X], (uint16_t)x);
    sx_win_put16(&d->memory[SX_WB_CREATE_Y], (uint16_t)y);
    put_text(d, SX_WB_CREATE_TEXT, text);
    return (call(d) == SX_WIN_OK) ? sx_win_get32(&d->memory[SX_WB_CREATE_HANDLE]) : 0;
}

static int set_text(SxWinDemo *d, uint32_t handle, const char *text)
{
    start(d, SX_WIN_SET_TEXT, SX_WB_SETTEXT_SIZE);
    sx_win_put32(&d->memory[SX_WB_SETTEXT_HANDLE], handle);
    put_text(d, SX_WB_SETTEXT_TEXT, text);
    return call(d);
}

static int close_window(SxWinDemo *d, uint32_t window)
{
    start(d, SX_WIN_CLOSE_WINDOW, SX_WB_CLOSE_SIZE);
    sx_win_put32(&d->memory[SX_WB_CLOSE_HANDLE], window);
    return call(d);
}

/* Wait with no time limit; the event record is then at SX_WB_WAIT_EVENT. */
static int wait_event(SxWinDemo *d)
{
    start(d, SX_WIN_WAIT_EVENT, SX_WB_WAIT_SIZE);
    sx_win_put32(&d->memory[SX_WB_WAIT_TIMEOUT], UINT32_MAX); /* -1 */
    return call(d);
}

/* ---- the program ---- */

static void demo(SxWinDemo *d)
{
    const uint32_t window = open_window(d, SX_WINDEMO_W, SX_WINDEMO_H, SX_WIN_FLAG_MINIMISE,
                                        "Window demo (MON 175B)");
    const uint32_t label = create(d, SX_WIN_LABEL, window, SX_WINDEMO_LABEL_X,
                                  SX_WINDEMO_LABEL_Y, "Clicks: 0");
    const uint32_t click = create(d, SX_WIN_BUTTON, window, SX_WINDEMO_CLICK_X,
                                  SX_WINDEMO_CLICK_Y, "Click me");
    const uint32_t close = create(d, SX_WIN_BUTTON, window, SX_WINDEMO_CLOSE_X,
                                  SX_WINDEMO_CLOSE_Y, "Close");
    if (window == 0 || label == 0 || click == 0 || close == 0)
    {
        return; /* refused; what was made is released with the program */
    }
    while (wait_event(d) == SX_WIN_OK) /* anything else: the program is being stopped */
    {
        const uint8_t *ev = &d->memory[SX_WB_WAIT_EVENT];
        const uint16_t kind = sx_win_get16(ev + SX_WE_KIND);
        const uint32_t element = sx_win_get32(ev + SX_WE_ELEMENT);
        if (kind == SX_WIN_EV_CLOSE || (kind == SX_WIN_EV_CLICK && element == close))
        {
            (void)close_window(d, window); /* ends either way */
            return;
        }
        if (kind == SX_WIN_EV_CLICK && element == click)
        {
            const int n = SDL_AddAtomicInt(&d->clicks, 1) + 1;
            char text[TEXT_SIZE];
            (void)snprintf(text, sizeof text, "Clicks: %d", n);
            (void)set_text(d, label, text); /* a refusal here leaves the old text */
        }
    }
}

static int SDLCALL demo_main(void *arg)
{
    SxWinDemo *d = arg;
    demo(d);
    SDL_SetAtomicInt(&d->running, 0);
    return 0;
}

SxWinDemo *sx_windemo_start(SxProcTable *t, SxWinService *w, const char *user)
{
    if (t == NULL || w == NULL || user == NULL)
    {
        return NULL;
    }
    SxWinDemo *d = SDL_calloc(1, sizeof *d);
    if (d == NULL)
    {
        return NULL;
    }
    d->procs = t;
    d->w = w;
    const SxProcStart s = {.name = "Window demo",
                           .user = user,
                           .what = "native program, MON 175B",
                           .machine = SX_MACHINE_NATIVE,
                           .session = 0, /* started from the desktop, in no session */
                           .memory_size = TEXT_AT + TEXT_SIZE};
    d->number = sx_proc_start(t, &s);
    if (d->number == 0)
    {
        SDL_free(d);
        return NULL;
    }
    d->mem = sx_proc_memory(t, d->number, &d->memory);
    SDL_SetAtomicInt(&d->running, 1);
    d->thread = SDL_CreateThread(demo_main, "windemo", d);
    if (d->thread == NULL)
    {
        (void)sx_proc_end(t, d->number); /* just started: it is there */
        SDL_free(d);
        return NULL;
    }
    return d;
}

bool sx_windemo_running(const SxWinDemo *d)
{
    return d != NULL && SDL_GetAtomicInt((SDL_AtomicInt *)&d->running) != 0;
}

int sx_windemo_clicks(const SxWinDemo *d)
{
    return (d != NULL) ? SDL_GetAtomicInt((SDL_AtomicInt *)&d->clicks) : 0;
}

void sx_windemo_stop(SxWinDemo *d)
{
    if (d == NULL)
    {
        return;
    }
    (void)sx_proc_stop(d->procs, d->number); /* ends its wait; a later call by it is refused */
    SDL_WaitThread(d->thread, NULL);
    (void)sx_proc_end(d->procs, d->number); /* only here, so it is there */
    SDL_free(d);
}
