/*
 * console.c - one console window's text grid, cursor and typed-ahead keys (see console.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "console.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

struct SxConsole
{
    SDL_Mutex *lock;
    SDL_Condition *key_ready;
    SDL_Condition *grid_changed; /* broadcast on every change of the grid, and at close */

    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    int col;
    int row;
    uint64_t key_waits;
    uint64_t wakes;       /* sx_console_wake calls: a waiting reader returns 0 */   /* sx_console_wait_keys calls that had to block (sx_console_key_waits) */
    bool changed;         /* for the window's drawing: cleared by sx_console_snapshot */
    uint64_t generation;  /* for readers outside the window: counts every grid change */

    uint16_t keys[SX_CONSOLE_KEYS]; /* ring: keys[head] is the oldest key not read */
    size_t head;
    size_t count;
    bool closed;
    bool bytes_only; /* sx_console_set_bytes_only */
    void (*output)(void *ctx, const char *text, size_t len); /* sx_console_set_output */
    void *output_ctx;
};

SxConsole *sx_console_create(void)
{
    SxConsole *c = calloc(1, sizeof *c);
    if (c == NULL)
    {
        return NULL;
    }
    c->lock = SDL_CreateMutex();
    c->key_ready = SDL_CreateCondition();
    c->grid_changed = SDL_CreateCondition();
    if (c->lock == NULL || c->key_ready == NULL || c->grid_changed == NULL)
    {
        sx_console_destroy(c);
        return NULL;
    }
    memset(c->grid, ' ', sizeof c->grid);
    c->changed = true;
    return c;
}

void sx_console_destroy(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    if (c->key_ready != NULL)
    {
        SDL_DestroyCondition(c->key_ready);
    }
    if (c->grid_changed != NULL)
    {
        SDL_DestroyCondition(c->grid_changed);
    }
    if (c->lock != NULL)
    {
        SDL_DestroyMutex(c->lock);
    }
    free(c);
}

/* Move every row up one and blank the bottom row. Called with the lock held. */
static void scroll_up(SxConsole *c)
{
    memmove(c->grid[0], c->grid[1], (size_t)(SX_CONSOLE_ROWS - 1) * SX_CONSOLE_COLS);
    memset(c->grid[SX_CONSOLE_ROWS - 1], ' ', SX_CONSOLE_COLS);
}

/* Called with the lock held. */
static void new_line(SxConsole *c)
{
    if (c->row == SX_CONSOLE_ROWS - 1)
    {
        scroll_up(c);
    }
    else
    {
        c->row++;
    }
}

int sx_console_write(SxConsole *c, const char *text, size_t len)
{
    if (c == NULL || (text == NULL && len > 0))
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    if (c->output != NULL && len > 0)
    {
        c->output(c->output_ctx, text, len);
    }
    for (size_t i = 0; i < len; i++)
    {
        uint8_t ch = (uint8_t)((uint8_t)text[i] & 0x7Fu); /* drop the parity bit */
        switch (ch)
        {
        case 0x0Du: /* CR, 015 */
            c->col = 0;
            break;
        case 0x0Au: /* LF, 012 */
            new_line(c);
            break;
        case 0x08u: /* BS, 010 */
            if (c->col > 0)
            {
                c->col--;
            }
            break;
        default:
            if (ch < 0x20u || ch == 0x7Fu)
            {
                break; /* BEL and the other control bytes draw nothing */
            }
            if (c->col == SX_CONSOLE_COLS)
            {
                /* The line is full: the next character goes on a new line. */
                c->col = 0;
                new_line(c);
            }
            c->grid[c->row][c->col] = (char)ch;
            c->col++;
            break;
        }
    }
    c->changed = true;
    c->generation++;
    SDL_BroadcastCondition(c->grid_changed);
    SDL_UnlockMutex(c->lock);
    return 0;
}

void sx_console_set_output(SxConsole *c, void (*fn)(void *ctx, const char *text, size_t len),
                           void *ctx)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->output = fn;
    c->output_ctx = ctx;
    SDL_UnlockMutex(c->lock);
}

int sx_console_put_key(SxConsole *c, uint16_t key)
{
    if (c == NULL)
    {
        return -1;
    }
    int result = -1;
    SDL_LockMutex(c->lock);
    if (c->bytes_only && key > 0xFFu)
    {
        SDL_UnlockMutex(c->lock);
        return 0; /* not kept: a running program reads bytes only */
    }
    if (!c->closed && c->count < SX_CONSOLE_KEYS)
    {
        c->keys[(c->head + c->count) % SX_CONSOLE_KEYS] = key;
        c->count++;
        result = 0;
        SDL_BroadcastCondition(c->key_ready); /* a reader and a waiter may both wait */
    }
    SDL_UnlockMutex(c->lock);
    return result;
}

/* Take the oldest key. Called with the lock held and count > 0. */
static int take_key(SxConsole *c)
{
    int key = c->keys[c->head];
    c->head = (c->head + 1) % SX_CONSOLE_KEYS;
    c->count--;
    return key;
}

int sx_console_read_key(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    int key = -1;
    SDL_LockMutex(c->lock);
    while (c->count == 0 && !c->closed)
    {
        SDL_WaitCondition(c->key_ready, c->lock);
    }
    if (c->count > 0)
    {
        key = take_key(c);
    }
    SDL_UnlockMutex(c->lock);
    return key;
}

int sx_console_poll_key(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    int key = -1;
    SDL_LockMutex(c->lock);
    if (c->count > 0)
    {
        key = take_key(c);
    }
    SDL_UnlockMutex(c->lock);
    return key;
}

void sx_console_set_bytes_only(SxConsole *c, bool on)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->bytes_only = on;
    if (on)
    {
        /* Drop the editing keys already waiting; the bytes keep their order. */
        size_t kept = 0;
        for (size_t i = 0; i < c->count; i++)
        {
            const uint16_t k = c->keys[(c->head + i) % SX_CONSOLE_KEYS];
            if (k <= 0xFFu)
            {
                c->keys[(c->head + kept) % SX_CONSOLE_KEYS] = k;
                kept++;
            }
        }
        c->count = kept;
    }
    SDL_UnlockMutex(c->lock);
}

size_t sx_console_peek_keys(SxConsole *c, uint16_t *out, size_t max)
{
    if (c == NULL || (out == NULL && max > 0))
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const size_t n = c->count;
    for (size_t i = 0; i < n && i < max; i++)
    {
        out[i] = c->keys[(c->head + i) % SX_CONSOLE_KEYS];
    }
    SDL_UnlockMutex(c->lock);
    return n;
}

int sx_console_wait_keys(SxConsole *c, size_t seen)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    if (c->count <= seen && !c->closed)
    {
        /* A reader is about to wait: tell watchers (a test types only then). */
        c->key_waits++;
        SDL_BroadcastCondition(c->grid_changed);
    }
    const uint64_t wakes = c->wakes;
    while (c->count <= seen && !c->closed && c->wakes == wakes)
    {
        SDL_WaitCondition(c->key_ready, c->lock);
    }
    const int more = (c->count > seen) ? 1 : 0;
    SDL_UnlockMutex(c->lock);
    return more;
}

void sx_console_wake(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->wakes++;
    SDL_BroadcastCondition(c->key_ready);
    SDL_UnlockMutex(c->lock);
}

uint64_t sx_console_key_waits(SxConsole *c)
{
    if (c == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    const uint64_t n = c->key_waits;
    SDL_UnlockMutex(c->lock);
    return n;
}

void sx_console_close(SxConsole *c)
{
    if (c == NULL)
    {
        return;
    }
    SDL_LockMutex(c->lock);
    c->closed = true;
    SDL_BroadcastCondition(c->key_ready);
    SDL_BroadcastCondition(c->grid_changed);
    SDL_UnlockMutex(c->lock);
}

uint64_t sx_console_read_grid(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                              int *cur_col, int *cur_row)
{
    if (c == NULL || out == NULL)
    {
        return 0;
    }
    SDL_LockMutex(c->lock);
    memcpy(out, c->grid, sizeof c->grid);
    if (cur_col != NULL)
    {
        *cur_col = c->col;
    }
    if (cur_row != NULL)
    {
        *cur_row = c->row;
    }
    const uint64_t gen = c->generation;
    SDL_UnlockMutex(c->lock);
    return gen;
}

int sx_console_wait_change(SxConsole *c, uint64_t seen, uint32_t timeout_ms)
{
    if (c == NULL)
    {
        return -1;
    }
    const uint64_t deadline = SDL_GetTicks() + timeout_ms;
    SDL_LockMutex(c->lock);
    int rc = 0;
    while (c->generation == seen && !c->closed)
    {
        const uint64_t now = SDL_GetTicks();
        if (now >= deadline)
        {
            rc = 1;
            break;
        }
        (void)SDL_WaitConditionTimeout(c->grid_changed, c->lock, (Sint32)(deadline - now));
    }
    if (rc == 0 && c->generation == seen)
    {
        rc = -1; /* closed with no change */
    }
    SDL_UnlockMutex(c->lock);
    return rc;
}

int sx_console_column(SxConsole *c)
{
    if (c == NULL)
    {
        return -1;
    }
    SDL_LockMutex(c->lock);
    const int col = c->col;
    SDL_UnlockMutex(c->lock);
    return col;
}

bool sx_console_snapshot(SxConsole *c, char out[SX_CONSOLE_ROWS][SX_CONSOLE_COLS],
                         int *cur_col, int *cur_row)
{
    if (c == NULL || out == NULL || cur_col == NULL || cur_row == NULL)
    {
        return false;
    }
    SDL_LockMutex(c->lock);
    memcpy(out, c->grid, sizeof c->grid);
    /* A full line leaves the cursor past the last column; it is drawn on the last column. */
    *cur_col = c->col < SX_CONSOLE_COLS ? c->col : SX_CONSOLE_COLS - 1;
    *cur_row = c->row;
    bool changed = c->changed;
    c->changed = false;
    SDL_UnlockMutex(c->lock);
    return changed;
}
