/*
 * wincall.h - MON 175B, the sintranx window call: windows, screen elements and their events for
 * every program (ND-100, ND-500 and native).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * NOT an ND call. Owner decisions 2026-12-02 (src/docs/plan-native-apps.md): one monitor call
 * number, 175B (UserDef5, free in SINTRAN III K, L and M), with a function code saying which
 * job, as 200B XMSG works. Its description is NDInsight Developer/MON/calls/175B_UserDef5.yaml;
 * every change here (a function code, the call record, an event) updates that file too.
 *
 * One call record (SxWinCall) carries every function: the caller fills the function code and
 * the inputs, the service fills the outputs and the status. Native programs pass the record
 * directly; for an emulated program the CPU side copies the record in from the program's memory
 * and back out (not built yet: ndmonlib needs a host hook for an ND-100 entry).
 *
 * Ownership: every window and element belongs to an owner, the number of the program's session.
 * A program only reaches its own; another owner's handle gives SX_WIN_NO_SUCH_HANDLE, the same
 * answer as a handle that never existed, so nothing is learned about other programs' windows.
 * When a program ends, sx_win_release_owner frees all it holds. A handle carries a generation
 * count, so a handle kept after its window was closed is refused, never confused with a new one.
 *
 * Threads: the calls run on the kernel thread (or a native program's thread); the desktop (UI
 * thread) draws, turns mouse clicks into events and creates and closes the real windows. One
 * lock covers the service; no call holds it while waiting for another thread, except
 * sx_win_wait, which waits on a condition and so releases it.
 */
#ifndef WINCALL_H
#define WINCALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "wm.h"

#define SX_WIN_MON_NUMBER 0175 /* MON 175B, octal */

/* Limits; going over one is a named error, never a silent cut. */
#define SX_WIN_OBJECTS        512 /* windows and elements of every program together */
#define SX_WIN_OWNERS         32  /* programs using windows at once */
#define SX_WIN_WINDOWS_EACH   16  /* windows one program may hold */
#define SX_WIN_ELEMENTS_EACH  128 /* elements one program may hold */
#define SX_WIN_QUEUE          64  /* events waiting for one program */
#define SX_WIN_TEXT_MAX       80  /* a title or an element's text, bytes, with its end zero */
#define SX_WIN_MIN_SIZE       32  /* smallest window content, pixels */
#define SX_WIN_MAX_SIZE       2000

/** The function codes (the record's `function`). */
typedef enum
{
    SX_WIN_OPEN_WINDOW = 1,  /* in: text (title), w, h. out: handle (the window) */
    SX_WIN_CLOSE_WINDOW = 2, /* in: handle (a window); its elements go with it */
    SX_WIN_ADD_LABEL = 3,    /* in: handle (a window), x, y, text. out: handle (the label) */
    SX_WIN_ADD_BUTTON = 4,   /* in: handle (a window), x, y, text. out: handle (the button) */
    SX_WIN_WAIT_EVENT = 5,   /* in: flags (SX_WIN_POLL: do not wait). out: event */
    SX_WIN_SET_TEXT = 6      /* in: handle (a label or button), text */
} SxWinFunction;

/** Status: 0, or one of these. */
typedef enum
{
    SX_WIN_OK = 0,
    SX_WIN_BAD_FUNCTION = -1,  /* no such function code */
    SX_WIN_BAD_ARGUMENT = -2,  /* a size, position or text out of range */
    SX_WIN_NO_SUCH_HANDLE = -3, /* closed, never made, or another program's */
    SX_WIN_WRONG_KIND = -4,    /* a window where an element was asked for, or the other way */
    SX_WIN_TOO_MANY = -5,      /* over a limit above */
    SX_WIN_NO_EVENT = -6,      /* WAIT-EVENT with SX_WIN_POLL and nothing queued */
    SX_WIN_WAKE = -7           /* the wait was woken (the program is being stopped) */
} SxWinStatus;

#define SX_WIN_POLL 0x0001u /* WAIT-EVENT flag: answer at once */

/** Event kinds. */
typedef enum
{
    SX_WIN_EV_NONE = 0,
    SX_WIN_EV_CLICK = 1, /* a button was clicked: element, x, y in the window */
    SX_WIN_EV_CLOSE = 2  /* the window's close box was clicked; the program decides */
} SxWinEventKind;

typedef struct
{
    uint16_t kind;    /* SxWinEventKind */
    uint16_t window;  /* the window's handle */
    uint16_t element; /* the element's handle, 0 when none */
    int16_t x;        /* in the window's content, pixels */
    int16_t y;
    uint16_t lost;    /* 1 when events were dropped (queue full) since the last event delivered */
} SxWinEvent;

/** The call record: one for every function. */
typedef struct
{
    uint16_t function; /* SxWinFunction */
    uint16_t handle;   /* in or out, as the function says */
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint16_t flags;
    char text[SX_WIN_TEXT_MAX];
    SxWinEvent event; /* out, WAIT-EVENT */
    int16_t status;   /* out: SxWinStatus */
} SxWinCall;

typedef struct SxWinService SxWinService;

/** @brief Make the service (NULL: out of memory). */
SxWinService *sx_win_create(void);

/** @brief End the service and everything in it (NULL: nothing). */
void sx_win_destroy(SxWinService *w);

/**
 * @brief Run one call for a program.
 * @param w The service.
 * @param owner The program's session number (not 0).
 * @param call The record: function and inputs in, outputs and status out.
 * @return The status, also put in call->status. WAIT-EVENT without SX_WIN_POLL and nothing
 *         queued answers SX_WIN_NO_EVENT here: this function never blocks; the caller waits
 *         with sx_win_wait (native) or its run library's wait (emulated), then calls again.
 */
int sx_win_call(SxWinService *w, uint32_t owner, SxWinCall *call);

/**
 * @brief Wait until the owner has an event, it is woken, or timeout_ms passes.
 * @return 0 an event is waiting; SX_WIN_WAKE woken; SX_WIN_NO_EVENT the time ran out.
 */
int sx_win_wait(SxWinService *w, uint32_t owner, int timeout_ms);

/** @brief Wake the owner's wait (the program is being stopped). */
void sx_win_wake(SxWinService *w, uint32_t owner);

/** @brief Free all an owner holds: windows, elements, events. The desktop closes the windows. */
void sx_win_release_owner(SxWinService *w, uint32_t owner);

/* ---- the desktop's side (UI thread) ---- */

/**
 * @brief The next window opened by a program and not yet on screen.
 * @param title Gets its title (SX_WIN_TEXT_MAX bytes).
 * @return Its handle, or 0 when none.
 */
uint16_t sx_win_next_new(SxWinService *w, char *title, int *width, int *height);

/** @brief Record the desktop's window id for a program window (marks it shown). */
void sx_win_set_shown(SxWinService *w, uint16_t window, int wm_id);

/** @brief The desktop id of the next program window that was closed or released, or -1. */
int sx_win_next_gone(SxWinService *w);

/** @brief A click in a program window's content at x, y (content pixels): an event if on a button. */
void sx_win_click(SxWinService *w, uint16_t window, int x, int y);

/** @brief The close box of a program window was clicked: a CLOSE event for its program. */
void sx_win_close_box(SxWinService *w, uint16_t window);

/** @brief Draw a program window's elements in its content rectangle. */
void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint16_t window, SxRect content);

/** @brief Handles in use (tests). */
size_t sx_win_count(SxWinService *w);

#endif /* WINCALL_H */
