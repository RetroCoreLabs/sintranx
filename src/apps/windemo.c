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

struct SxWinDemo
{
    SxWinService *w;
    uint32_t owner;
    SDL_Thread *thread;
    SDL_AtomicInt running;
    SDL_AtomicInt clicks;
    SDL_AtomicInt stop; /* set by sx_windemo_stop: a stop between a poll and a wait is not lost */
};

/* One call; the record is filled here so the program reads like a list of calls. */
static int win(SxWinDemo *d, SxWinCall *c, SxWinFunction f, uint16_t handle, int x, int y,
               const char *text)
{
    memset(c, 0, sizeof *c);
    c->function = (uint16_t)f;
    c->handle = handle;
    c->x = (int16_t)x;
    c->y = (int16_t)y;
    (void)snprintf(c->text, sizeof c->text, "%s", (text != NULL) ? text : "");
    return sx_win_call(d->w, d->owner, c);
}

static int SDLCALL demo_main(void *arg)
{
    SxWinDemo *d = arg;
    SxWinCall c;
    memset(&c, 0, sizeof c);
    c.function = SX_WIN_OPEN_WINDOW;
    c.w = SX_WINDEMO_W;
    c.h = SX_WINDEMO_H;
    (void)snprintf(c.text, sizeof c.text, "Window demo (MON 175B)");
    if (sx_win_call(d->w, d->owner, &c) != SX_WIN_OK)
    {
        SDL_SetAtomicInt(&d->running, 0);
        return 1;
    }
    const uint16_t window = c.handle;
    (void)win(d, &c, SX_WIN_ADD_LABEL, window, SX_WINDEMO_LABEL_X, SX_WINDEMO_LABEL_Y,
              "Clicks: 0");
    const uint16_t label = c.handle;
    (void)win(d, &c, SX_WIN_ADD_BUTTON, window, SX_WINDEMO_CLICK_X, SX_WINDEMO_CLICK_Y,
              "Click me");
    const uint16_t click = c.handle;
    (void)win(d, &c, SX_WIN_ADD_BUTTON, window, SX_WINDEMO_CLOSE_X, SX_WINDEMO_CLOSE_Y, "Close");
    const uint16_t close = c.handle;

    while (SDL_GetAtomicInt(&d->stop) == 0)
    {
        memset(&c, 0, sizeof c);
        c.function = SX_WIN_WAIT_EVENT;
        c.flags = SX_WIN_POLL;
        const int st = sx_win_call(d->w, d->owner, &c);
        if (st == SX_WIN_NO_EVENT)
        {
            /* Nothing yet: wait as a program does, then ask again. Woken means stopped. */
            if (sx_win_wait(d->w, d->owner, 1000) == SX_WIN_WAKE)
            {
                break;
            }
            continue;
        }
        if (st != SX_WIN_OK)
        {
            break; /* released while running: its window is already gone */
        }
        if (c.event.kind == SX_WIN_EV_CLOSE ||
            (c.event.kind == SX_WIN_EV_CLICK && c.event.element == close))
        {
            (void)win(d, &c, SX_WIN_CLOSE_WINDOW, window, 0, 0, NULL);
            break;
        }
        if (c.event.kind == SX_WIN_EV_CLICK && c.event.element == click)
        {
            const int n = SDL_AddAtomicInt(&d->clicks, 1) + 1;
            char text[SX_WIN_TEXT_MAX];
            (void)snprintf(text, sizeof text, "Clicks: %d", n);
            (void)win(d, &c, SX_WIN_SET_TEXT, label, 0, 0, text);
        }
    }
    SDL_SetAtomicInt(&d->running, 0);
    return 0;
}

SxWinDemo *sx_windemo_start(SxWinService *w, uint32_t owner)
{
    if (w == NULL || owner == 0)
    {
        return NULL;
    }
    SxWinDemo *d = SDL_calloc(1, sizeof *d);
    if (d == NULL)
    {
        return NULL;
    }
    d->w = w;
    d->owner = owner;
    SDL_SetAtomicInt(&d->running, 1);
    d->thread = SDL_CreateThread(demo_main, "windemo", d);
    if (d->thread == NULL)
    {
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

void sx_windemo_stop(SxWinService *w, SxWinDemo *d)
{
    if (d == NULL)
    {
        return;
    }
    SDL_SetAtomicInt(&d->stop, 1);
    if (sx_windemo_running(d))
    {
        sx_win_release_owner(w, d->owner);
    }
    SDL_WaitThread(d->thread, NULL);
    sx_win_release_owner(w, d->owner); /* anything left after a normal end */
    SDL_free(d);
}
