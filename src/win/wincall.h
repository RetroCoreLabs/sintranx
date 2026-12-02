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
 * job, as 200B XMSG works. Built to src/docs/window-call-design.md ("the design" below), which
 * defines every field. Its description for other projects is NDInsight
 * Developer/MON/calls/175B_UserDef5.yaml; every change here updates both.
 *
 * One request block in the program's memory carries every function. Fields are named by byte
 * offset, never by a C structure: 16-bit words high byte first, 32-bit values high word first
 * (design section 3). sx_win_put16 and its sisters fill and read a block.
 *
 * Built: QUERY, HELLO, OPEN-WINDOW, CLOSE-WINDOW, CREATE-ELEMENT (label, button, container),
 * SET-TEXT, and WAIT-EVENT with click and close box events. Every other function code answers
 * BAD-FUNCTION, the resizable and maximise window flags answer RESERVED-NOT-ZERO, and QUERY's
 * feature bits name only what is built. ND programs do not reach the call (plan W4).
 *
 * Ownership: a program is made known with sx_win_add_program, and everything it opens is its
 * own. Another program's handle gives SX_WIN_NO_SUCH_HANDLE, the same answer as a handle that
 * never existed, so nothing is learned about other programs' windows. sx_win_release_owner
 * frees all a program holds and ends its wait; a later call by it answers SX_WIN_WOKEN. A
 * handle carries a generation count, so a handle kept after its window was closed is refused,
 * never confused with a new one.
 *
 * Threads: the calls run on the kernel thread (or a native program's thread); the desktop (UI
 * thread) draws, turns mouse clicks into events and creates and closes the real windows. One
 * lock covers the service; a program's memory is read and written outside it. Only sx_win_wait
 * waits, on a condition, which releases the lock.
 */
#ifndef WINCALL_H
#define WINCALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "wm.h"

#define SX_WIN_MON_NUMBER 0175 /* MON 175B, octal */
#define SX_WIN_VERSION    1    /* the layout and interface version (design sections 4 and 6) */

/* Limits (design section 13); going over one is SX_WIN_TOO_MANY, never a silent cut. */
#define SX_WIN_PROGRAMS      32   /* programs using windows at once */
#define SX_WIN_WINDOWS_EACH  16   /* windows one program may hold */
#define SX_WIN_ELEMENTS_EACH 256  /* elements one program may hold */
#define SX_WIN_QUEUE         64   /* events waiting for one program */
#define SX_WIN_TEXT_MAX      4096 /* bytes in one text */
#define SX_WIN_BLOCK_MAX     256  /* bytes in one request block */
#define SX_WIN_MIN_SIZE      32   /* smallest window content, pixels */
#define SX_WIN_MAX_SIZE      2000

/** The function codes (design section 5). */
typedef enum
{
    SX_WIN_QUERY = 0,
    SX_WIN_HELLO = 1,
    SX_WIN_OPEN_WINDOW = 0100,
    SX_WIN_CLOSE_WINDOW = 0101,
    SX_WIN_CREATE_ELEMENT = 0200,
    SX_WIN_SET_TEXT = 0204,
    SX_WIN_WAIT_EVENT = 0300
} SxWinFunction;

/** Status: 0, or one of these (design section 11). */
typedef enum
{
    SX_WIN_OK = 0,
    SX_WIN_BAD_FUNCTION = -1,   /* no such function code */
    SX_WIN_BAD_ARGUMENT = -2,   /* a field out of range; the detail names it */
    SX_WIN_NO_SUCH_HANDLE = -3, /* closed, never made, or another program's */
    SX_WIN_WRONG_KIND = -4,     /* a handle of the wrong kind */
    SX_WIN_TOO_MANY = -5,       /* over a limit; the detail is QUERY's offset of that limit */
    SX_WIN_NO_EVENT = -6,       /* nothing queued, or the timeout ran out */
    SX_WIN_WOKEN = -7,          /* the program is being stopped */
    SX_WIN_BAD_ADDRESS = -8,    /* outside the program's own memory */
    SX_WIN_BAD_VERSION = -9,    /* a layout version this sintranx does not know */
    SX_WIN_TOO_OLD = -10,       /* HELLO asked for more than this sintranx has */
    SX_WIN_RESERVED_NOT_ZERO = -11, /* a reserved field or an unknown bit is set */
    SX_WIN_BAD_SIZE = -12,      /* the block is too small for the function, or too large */
    SX_WIN_MUST_WAIT = 1        /* sx_win_call only, never in a block: wait, then call again */
} SxWinStatus;

/** Byte offsets in the request block: the header, then each function's own fields. */
enum
{
    SX_WB_FUNCTION = 0,
    SX_WB_VERSION = 2,
    SX_WB_SIZE = 4, /* 32 bits */
    SX_WB_STATUS = 8,
    SX_WB_FLAGS = 10,
    SX_WB_DETAIL = 12,
    SX_WB_RESERVED = 14,
    SX_WB_HEADER_SIZE = 16,

    SX_WB_QUERY_VERSION = 16,
    SX_WB_QUERY_LOWEST = 18,
    SX_WB_QUERY_FEATURES = 20, /* 32 bits: SX_WIN_FEATURE_ */
    SX_WB_QUERY_WINDOWS = 24,
    SX_WB_QUERY_ELEMENTS = 26,
    SX_WB_QUERY_EVENTS = 28,
    SX_WB_QUERY_TEXT = 30,
    SX_WB_QUERY_BATCH = 32, /* 32 bits */
    SX_WB_QUERY_SCREEN_W = 36,
    SX_WB_QUERY_SCREEN_H = 38,
    SX_WB_QUERY_SIZE = 40,

    SX_WB_HELLO_NEEDED = 16,
    SX_WB_HELLO_RESERVED = 18,
    SX_WB_HELLO_SIZE = 20,

    SX_WB_OPEN_W = 16,
    SX_WB_OPEN_H = 18,
    SX_WB_OPEN_FLAGS = 20, /* SX_WIN_FLAG_ */
    SX_WB_OPEN_RESERVED = 22,
    SX_WB_OPEN_TITLE = 24, /* 32 bits, an address */
    SX_WB_OPEN_TITLE_LEN = 28,
    SX_WB_OPEN_RESERVED2 = 30,
    SX_WB_OPEN_HANDLE = 32, /* out, 32 bits */
    SX_WB_OPEN_SIZE = 36,

    SX_WB_CLOSE_HANDLE = 16, /* 32 bits */
    SX_WB_CLOSE_SIZE = 20,

    SX_WB_CREATE_KIND = 16, /* SxWinElementKind */
    SX_WB_CREATE_RESERVED = 18,
    SX_WB_CREATE_PARENT = 20, /* 32 bits */
    SX_WB_CREATE_X = 24,
    SX_WB_CREATE_Y = 26,
    SX_WB_CREATE_W = 28, /* 0: the element's natural size */
    SX_WB_CREATE_H = 30,
    SX_WB_CREATE_TEXT = 32, /* 32 bits, an address */
    SX_WB_CREATE_TEXT_LEN = 36,
    SX_WB_CREATE_RESERVED2 = 38,
    SX_WB_CREATE_HANDLE = 40, /* out, 32 bits */
    SX_WB_CREATE_SIZE = 44,

    SX_WB_SETTEXT_HANDLE = 16, /* 32 bits */
    SX_WB_SETTEXT_TEXT = 20,   /* 32 bits, an address */
    SX_WB_SETTEXT_LEN = 24,
    SX_WB_SETTEXT_RESERVED = 26,
    SX_WB_SETTEXT_SIZE = 28,

    SX_WB_WAIT_TIMEOUT = 16, /* 32 bits, signed milliseconds: 0 at once, -1 no limit */
    SX_WB_WAIT_MASK = 20,    /* 32 bits: bit n = event kind n; 0 = all */
    SX_WB_WAIT_EVENT = 24,   /* out: the event record */
    SX_WB_WAIT_SIZE = 56
};

/** Byte offsets in the event record (design section 9). */
enum
{
    SX_WE_KIND = 0,
    SX_WE_LOST = 2,
    SX_WE_WINDOW = 4,  /* 32 bits */
    SX_WE_ELEMENT = 8, /* 32 bits */
    SX_WE_X = 12,
    SX_WE_Y = 14,
    SX_WE_BUTTONS = 16,
    SX_WE_KEY = 18,
    SX_WE_CHARACTER = 20,
    SX_WE_RESERVED = 22,
    SX_WE_VALUE = 24, /* 32 bits */
    SX_WE_TIME = 28,  /* 32 bits, milliseconds since the program was made known */
    SX_WE_SIZE = 32
};

/** Event kinds that are built; the design numbers 1 to 13. */
typedef enum
{
    SX_WIN_EV_CLICK = 1, /* a button was clicked; x, y in the button */
    SX_WIN_EV_CLOSE = 2  /* the window's close box was clicked; the program decides */
} SxWinEventKind;
#define SX_WIN_EV_LAST 13

/** Element kinds (design section 8, stage 1). */
typedef enum
{
    SX_WIN_LABEL = 1,
    SX_WIN_BUTTON = 2,
    SX_WIN_CONTAINER = 3
} SxWinElementKind;

/** Handle kinds: the high byte of a handle (design section 7). */
typedef enum
{
    SX_WIN_KIND_WINDOW = 1,
    SX_WIN_KIND_ELEMENT = 2
} SxWinHandleKind;

/* OPEN-WINDOW flags. Bits 0 (resizable) and 2 (maximise button) are in the design, not built. */
#define SX_WIN_FLAG_NO_CLOSE 0x0002u
#define SX_WIN_FLAG_MINIMISE 0x0008u

/* QUERY feature bits. */
#define SX_WIN_FEATURE_WINDOWS  0x0001u
#define SX_WIN_FEATURE_ELEMENTS 0x0002u

/**
 * A program's memory, as the call reaches it. Addresses are in the program's own unit (an
 * ND-100 word, an ND-500 byte, a byte offset in a native program's memory); lengths are always
 * bytes. Both functions return false, having moved nothing, when any byte is outside it.
 */
typedef struct
{
    void *context;
    bool (*read)(void *context, uint32_t address, size_t length, uint8_t *to);
    bool (*write)(void *context, uint32_t address, size_t length, const uint8_t *from);
} SxWinMemory;

/** The memory a native program hands over: an address is a byte offset into it. */
typedef struct
{
    uint8_t *base;
    size_t size;
} SxWinNativeMemory;

/** What a WAIT-EVENT that must wait asked for. */
typedef struct
{
    uint32_t mask;
    int32_t timeout_ms; /* -1: no limit */
} SxWinWait;

typedef struct SxWinService SxWinService;

/* ---- fields of a block ---- */

/** @brief Put a 16-bit value at p, high byte first. */
static inline void sx_win_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8u);
    p[1] = (uint8_t)(v & 0xFFu);
}

/** @brief Put a 32-bit value at p, high word first. */
static inline void sx_win_put32(uint8_t *p, uint32_t v)
{
    sx_win_put16(p, (uint16_t)(v >> 16u));
    sx_win_put16(p + 2, (uint16_t)(v & 0xFFFFu));
}

/** @brief The 16-bit value at p. */
static inline uint16_t sx_win_get16(const uint8_t *p)
{
    return (uint16_t)(((uint32_t)p[0] << 8u) | p[1]);
}

/** @brief The 32-bit value at p. */
static inline uint32_t sx_win_get32(const uint8_t *p)
{
    return ((uint32_t)sx_win_get16(p) << 16u) | sx_win_get16(p + 2);
}

/** @brief The signed 16-bit value at p (two's complement). */
static inline int sx_win_get16s(const uint8_t *p)
{
    const int v = sx_win_get16(p);
    return (v >= 0x8000) ? (v - 0x10000) : v;
}

/** @brief Memory access to a native program's memory; m is kept, not copied. */
SxWinMemory sx_win_native_memory(SxWinNativeMemory *m);

/* ---- the program's side ---- */

/** @brief Make the service (NULL: out of memory). */
SxWinService *sx_win_create(void);

/** @brief End the service and everything in it (NULL: nothing). */
void sx_win_destroy(SxWinService *w);

/**
 * @brief Make a program known, before its first call.
 * @param w The service.
 * @param owner The program's number (not 0, not in use).
 * @return 0; SX_WIN_BAD_ARGUMENT; SX_WIN_TOO_MANY: no room for another program.
 */
int sx_win_add_program(SxWinService *w, uint32_t owner);

/**
 * @brief Run one call for a program; never blocks.
 * @param w The service.
 * @param owner The program's number.
 * @param mem The program's memory.
 * @param block Address of the request block.
 * @param wait Gets the wait asked for when SX_WIN_MUST_WAIT is returned.
 * @return The status, also written into the block; or SX_WIN_MUST_WAIT (a WAIT-EVENT with
 *         nothing queued and a timeout other than 0; the block is unchanged): the caller waits
 *         with sx_win_wait (native) or its run library's wait (emulated) and calls again, or
 *         ends the call with sx_win_end_wait.
 */
int sx_win_call(SxWinService *w, uint32_t owner, const SxWinMemory *mem, uint32_t block,
                SxWinWait *wait);

/**
 * @brief Wait until an event of the mask is queued, the owner is woken, or the time runs out.
 * @param w The service.
 * @param owner The program's number.
 * @param mask Bit n = event kind n; 0 = all.
 * @param timeout_ms Milliseconds; -1 no limit.
 * @return 0 an event is waiting; SX_WIN_WOKEN (also: no such program, or it was released);
 *         SX_WIN_NO_EVENT the time ran out.
 */
int sx_win_wait(SxWinService *w, uint32_t owner, uint32_t mask, int32_t timeout_ms);

/**
 * @brief End a WAIT-EVENT that got no event: write its status into the block.
 * @return The status, or SX_WIN_BAD_ADDRESS.
 */
int sx_win_end_wait(const SxWinMemory *mem, uint32_t block, int status);

/**
 * @brief The whole call as a native program makes it: sx_win_call, and the wait on the
 *        program's own thread when it must wait.
 * @return The status, also written into the block.
 */
int sx_win_mon175(SxWinService *w, uint32_t owner, const SxWinMemory *mem, uint32_t block);

/** @brief Wake the owner's wait (the program is being stopped). */
void sx_win_wake(SxWinService *w, uint32_t owner);

/** @brief The program ended: free its windows, elements and events, and end its wait. */
void sx_win_release_owner(SxWinService *w, uint32_t owner);

/* ---- the desktop's side (UI thread) ---- */

/** @brief The desktop's size in pixels, for QUERY. */
void sx_win_set_screen(SxWinService *w, int width, int height);

/** A window a program opened, for the desktop to show. */
typedef struct
{
    uint32_t handle;
    int w;
    int h;
    uint16_t flags;                  /* SX_WIN_FLAG_ */
    char title[SX_WM_TITLE_MAX + 1]; /* UTF-8, cut between characters to what a title bar holds */
} SxWinNew;

/** @brief The next window opened by a program and not yet on screen; false when none. */
bool sx_win_next_new(SxWinService *w, SxWinNew *out);

/** @brief Record the desktop's window id for a program window (marks it shown). */
void sx_win_set_shown(SxWinService *w, uint32_t window, int wm_id);

/** @brief The desktop id of the next program window that was closed or released, or -1. */
int sx_win_next_gone(SxWinService *w);

/** @brief A click in a program window's content at x, y: an event if on a button. */
void sx_win_click(SxWinService *w, uint32_t window, int x, int y);

/** @brief The close box of a program window was clicked: a CLOSE event for its program. */
void sx_win_close_box(SxWinService *w, uint32_t window);

/** @brief Draw a program window's elements in its content rectangle. */
void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint32_t window, SxRect content);

/** @brief Handles in use (tests). */
size_t sx_win_count(SxWinService *w);

#endif /* WINCALL_H */
