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
 * Built: the functions of SxWinFunction, the element kinds of SxWinElementKind, and
 * the events of SxWinEventKind. Every other function code answers BAD-FUNCTION, and QUERY's
 * feature bits name only what is built.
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
 * waits, on a condition, which releases the lock. The clipboard is called on the UI thread
 * only, without the lock; drawing areas become pixels there too (picture.h).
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
#define SX_WIN_EDITS_EACH    16   /* EDIT-TEXT edits waiting for one program */
#define SX_WIN_TIMERS_EACH   16   /* timers one program may hold */
#define SX_WIN_TEXT_MAX      4096 /* bytes in one text */
#define SX_WIN_AREA_MAX      1048576 /* bytes in a text area */
#define SX_WIN_ROWS_MAX      4096 /* rows in a list */
#define SX_WIN_DRAWINGS_EACH 16   /* drawing areas one program may hold */
#define SX_WIN_BLOCK_MAX     256  /* bytes in one request block */
#define SX_WIN_MIN_SIZE      32   /* smallest window content, pixels */
#define SX_WIN_MAX_SIZE      2000
#define SX_WIN_PICTURE_MAX   256  /* a picture element's largest width and height, pixels */
#define SX_WIN_PICTURE_RGBA  1    /* SET-PICTURE format: 4 bytes a pixel, R G B A */

/** The function codes (design section 5). */
typedef enum
{
    SX_WIN_QUERY = 0,
    SX_WIN_HELLO = 1,
    SX_WIN_OPEN_WINDOW = 0100,
    SX_WIN_CLOSE_WINDOW = 0101,
    SX_WIN_SET_TITLE = 0102,
    SX_WIN_MOVE_RESIZE = 0103,
    SX_WIN_SHOW_HIDE = 0104,
    SX_WIN_REFUSE_CLOSE = 0105,
    SX_WIN_CREATE_ELEMENT = 0200,
    SX_WIN_DESTROY_ELEMENT = 0201,
    SX_WIN_SET_PROPERTY = 0202,
    SX_WIN_GET_PROPERTY = 0203,
    SX_WIN_SET_TEXT = 0204,
    SX_WIN_GET_TEXT = 0205,
    SX_WIN_REPLACE_TEXT = 0206,
    SX_WIN_READ_TEXT = 0207,
    SX_WIN_INSERT_ROW = 0210,
    SX_WIN_REMOVE_ROWS = 0211,
    SX_WIN_EDIT_TEXT = 0212,
    SX_WIN_WAIT_EVENT = 0300,
    SX_WIN_SET_TIMER = 0302,
    SX_WIN_CANCEL_TIMER = 0303,
    SX_WIN_FLUSH_EVENTS = 0304,
    SX_WIN_SUBMIT_BATCH = 0401,
    SX_WIN_SET_PICTURE = 0600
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

    SX_WB_REFUSE_HANDLE = 16, /* 32 bits: the window that was asked to close */
    SX_WB_REFUSE_SIZE = 20,

    SX_WB_TITLE_WINDOW = 16, /* 32 bits */
    SX_WB_TITLE_TEXT = 20,   /* 32 bits, an address */
    SX_WB_TITLE_LEN = 24,
    SX_WB_TITLE_RESERVED = 26,
    SX_WB_TITLE_SIZE = 28,

    SX_WB_MOVE_WINDOW = 16, /* 32 bits */
    SX_WB_MOVE_X = 20,      /* the window's top left corner on the desktop, signed */
    SX_WB_MOVE_Y = 22,
    SX_WB_MOVE_W = 24, /* the content's size */
    SX_WB_MOVE_H = 26,
    SX_WB_MOVE_SIZE = 28,

    SX_WB_SHOW_WINDOW = 16, /* 32 bits */
    SX_WB_SHOW_SHOWN = 20,  /* 1 show, 0 hide */
    SX_WB_SHOW_RESERVED = 22,
    SX_WB_SHOW_SIZE = 24,

    SX_WB_DESTROY_HANDLE = 16, /* 32 bits */
    SX_WB_DESTROY_SIZE = 20,

    SX_WB_PROP_HANDLE = 16, /* 32 bits */
    SX_WB_PROP_NUMBER = 20, /* SxWinProperty */
    SX_WB_PROP_RESERVED = 22,
    SX_WB_PROP_VALUE = 24, /* 32 bits, in or out */
    SX_WB_PROP_SIZE = 28,

    SX_WB_GETTEXT_HANDLE = 16, /* 32 bits */
    SX_WB_GETTEXT_TO = 20,     /* 32 bits, an address */
    SX_WB_GETTEXT_ROOM = 24,   /* bytes at that address; 0: only tell the length */
    SX_WB_GETTEXT_LEN = 26,    /* out */
    SX_WB_GETTEXT_SIZE = 28,

    SX_WB_REPLACE_HANDLE = 16, /* 32 bits */
    SX_WB_REPLACE_START = 20,  /* 32 bits */
    SX_WB_REPLACE_END = 24,    /* 32 bits */
    SX_WB_REPLACE_TEXT = 28,   /* 32 bits, an address */
    SX_WB_REPLACE_LEN = 32,
    SX_WB_REPLACE_RESERVED = 34,
    SX_WB_REPLACE_SIZE = 36,

    SX_WB_READ_HANDLE = 16, /* 32 bits */
    SX_WB_READ_START = 20,  /* 32 bits */
    SX_WB_READ_TO = 24,     /* 32 bits, an address */
    SX_WB_READ_WANTED = 28,
    SX_WB_READ_LEN = 30, /* out */
    SX_WB_READ_SIZE = 32,

    SX_WB_ROW_HANDLE = 16, /* 32 bits */
    SX_WB_ROW_ROW = 20,    /* 32 bits */
    SX_WB_ROW_TEXT = 24,   /* 32 bits, an address */
    SX_WB_ROW_LEN = 28,
    SX_WB_ROW_RESERVED = 30,
    SX_WB_ROW_SIZE = 32,

    SX_WB_REMOVE_HANDLE = 16, /* 32 bits */
    SX_WB_REMOVE_FIRST = 20,  /* 32 bits */
    SX_WB_REMOVE_COUNT = 24,  /* 32 bits */
    SX_WB_REMOVE_SIZE = 28,

    SX_WB_EDIT_HANDLE = 16, /* 32 bits */
    SX_WB_EDIT_EDIT = 20,   /* SxWinEdit */
    SX_WB_EDIT_RESERVED = 22,
    SX_WB_EDIT_SIZE = 24,

    SX_WB_TIMER_MS = 16,    /* 32 bits, 1 to 7FFFFFFF hex */
    SX_WB_TIMER_FLAGS = 20, /* SX_WIN_TIMER_REPEAT */
    SX_WB_TIMER_RESERVED = 22,
    SX_WB_TIMER_HANDLE = 24, /* out, 32 bits */
    SX_WB_TIMER_SIZE = 28,

    SX_WB_CANCEL_HANDLE = 16, /* 32 bits */
    SX_WB_CANCEL_SIZE = 20,

    SX_WB_FLUSH_MASK = 16, /* 32 bits, as WAIT-EVENT's */
    SX_WB_FLUSH_SIZE = 20,

    SX_WB_BATCH_AREA = 16,    /* 32 bits */
    SX_WB_BATCH_ADDRESS = 20, /* 32 bits */
    SX_WB_BATCH_LENGTH = 24,  /* 32 bits, bytes */
    SX_WB_BATCH_SIZE = 28,

    SX_WB_PICTURE_ELEMENT = 16, /* 32 bits */
    SX_WB_PICTURE_FORMAT = 20,  /* SX_WIN_PICTURE_RGBA */
    SX_WB_PICTURE_RESERVED = 22,
    SX_WB_PICTURE_ADDRESS = 24, /* 32 bits */
    SX_WB_PICTURE_LENGTH = 28,  /* 32 bits, bytes: width * height * 4 */
    SX_WB_PICTURE_SIZE = 32,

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

/** Event kinds that are built; the design numbers 1 to 14. x and y are in the element named,
 *  or in the window's content when element is 0. */
typedef enum
{
    SX_WIN_EV_CLICK = 1, /* a button was clicked; x, y in the button */
    SX_WIN_EV_CLOSE = 2, /* the window's close box was clicked; the program decides */
    SX_WIN_EV_KEY = 3,   /* a key: key code (SxWinKey) or character, and modifiers */
    SX_WIN_EV_MOUSE_DOWN = 4,
    SX_WIN_EV_MOUSE_UP = 5,
    SX_WIN_EV_MOUSE_MOVE = 6, /* only the latest waits in the queue */
    SX_WIN_EV_RESIZE = 7,     /* x, y: the content's new width and height; only the latest waits */
    SX_WIN_EV_FOCUS_IN = 8,
    SX_WIN_EV_FOCUS_OUT = 9,
    SX_WIN_EV_TIMER = 10, /* value: the timer's handle; at most one a timer waits */
    SX_WIN_EV_VALUE = 11, /* a list's chosen row changed; value: the row */
    SX_WIN_EV_TEXT = 12,  /* a text changed; value: its length */
    SX_WIN_EV_ENTER = 13, /* Enter in a text field; value: its length */
    SX_WIN_EV_ROW = 14,   /* a row chosen: double press or Enter; value: the row */
    SX_WIN_EV_REFUSED = 15 /* x: SxWinEdit, y: SxWinReason, value: the character, or 0 */
} SxWinEventKind;
#define SX_WIN_EV_LAST 15

/** Edits of a text (design section 18). */
typedef enum
{
    SX_WIN_EDIT_UNDO = 1,
    SX_WIN_EDIT_CUT = 2,
    SX_WIN_EDIT_COPY = 3,
    SX_WIN_EDIT_PASTE = 4
} SxWinEdit;

/** Why an edit was refused. */
typedef enum
{
    SX_WIN_REASON_NONE = 0,
    SX_WIN_REASON_NO_TEXT = 1,   /* the clipboard is empty, or the host would not give it */
    SX_WIN_REASON_NOT_LATIN = 2, /* a character not in ISO 8859-1 */
    SX_WIN_REASON_CONTROL = 3,   /* a control character the element does not hold */
    SX_WIN_REASON_LIMIT = 4,
    SX_WIN_REASON_READ_ONLY = 5,
    SX_WIN_REASON_HOST = 6,    /* the host did not take the text */
    SX_WIN_REASON_CHANGED = 7, /* the text or selection changed meanwhile */
    SX_WIN_REASON_MEMORY = 8
} SxWinReason;

/** Key codes; a key that has a character has key code 0 and the character instead. */
typedef enum
{
    SX_WIN_KEY_UP = 1,
    SX_WIN_KEY_DOWN = 2,
    SX_WIN_KEY_LEFT = 3,
    SX_WIN_KEY_RIGHT = 4,
    SX_WIN_KEY_HOME = 5,
    SX_WIN_KEY_END = 6,
    SX_WIN_KEY_PAGE_UP = 7,
    SX_WIN_KEY_PAGE_DOWN = 8,
    SX_WIN_KEY_INSERT = 9,
    SX_WIN_KEY_DELETE = 10,
    SX_WIN_KEY_F1 = 21 /* F2 to F12 follow */
} SxWinKey;

/* The event record's mouse buttons and modifier keys. */
#define SX_WIN_BUTTON_LEFT   0x0001u
#define SX_WIN_BUTTON_RIGHT  0x0002u
#define SX_WIN_BUTTON_MIDDLE 0x0004u
#define SX_WIN_MOD_SHIFT     0x0100u
#define SX_WIN_MOD_CTRL      0x0200u
#define SX_WIN_MOD_ALT       0x0400u

/** Element properties (design section 8). */
typedef enum
{
    SX_WIN_PROP_VISIBLE = 1,
    SX_WIN_PROP_ENABLED = 2,
    SX_WIN_PROP_X = 3,
    SX_WIN_PROP_Y = 4,
    SX_WIN_PROP_W = 5, /* 0: natural again */
    SX_WIN_PROP_H = 6,
    SX_WIN_PROP_TEXT_COLOUR = 7,
    SX_WIN_PROP_BACKGROUND = 8, /* 0: none */
    SX_WIN_PROP_VALUE = 9,      /* a list's chosen row; SX_WIN_NO_ROW none */
    SX_WIN_PROP_TEXT_LENGTH = 0100,
    SX_WIN_PROP_SELECT_START = 0101,
    SX_WIN_PROP_SELECT_END = 0102, /* the cursor */
    SX_WIN_PROP_READ_ONLY = 0103,
    SX_WIN_PROP_ROWS = 0104,
    SX_WIN_PROP_KEYBOARD = 0105,
    SX_WIN_PROP_EDITS = 0106,     /* bit n: edit n can be done now */
    SX_WIN_PROP_UNDO_STEPS = 0107 /* only 0 can be set */
} SxWinProperty;

/* A colour field: kind in the high byte, value below (design section 10). */
#define SX_WIN_COLOUR_ROLE 0x01000000u /* a theme role, SxWinRole */
#define SX_WIN_COLOUR_RGB  0x03000000u /* red, green, blue */

/** Theme colour roles. */
typedef enum
{
    SX_WIN_ROLE_BACKGROUND = 1,
    SX_WIN_ROLE_PANEL = 2,
    SX_WIN_ROLE_HEADING = 3,
    SX_WIN_ROLE_HEADING_TEXT = 4,
    SX_WIN_ROLE_TEXT = 5,
    SX_WIN_ROLE_DIM_TEXT = 6,
    SX_WIN_ROLE_SELECTED = 7,
    SX_WIN_ROLE_SELECTED_TEXT = 8,
    SX_WIN_ROLE_LINE = 9
} SxWinRole;

#define SX_WIN_NO_ROW 0xFFFFFFFFu

/** Element kinds (design sections 8, 18 and 19). */
typedef enum
{
    SX_WIN_LABEL = 1,
    SX_WIN_BUTTON = 2,
    SX_WIN_CONTAINER = 3,
    SX_WIN_MENU_BAR = 4,
    SX_WIN_MENU = 5,
    SX_WIN_MENU_ITEM = 6,
    SX_WIN_TEXT_AREA = 7,
    SX_WIN_TEXT_FIELD = 8,
    SX_WIN_LIST = 9,
    SX_WIN_DRAWING = 10,
    SX_WIN_PICTURE = 11 /* design section 20 */
} SxWinElementKind;

/** Handle kinds: the high byte of a handle (design section 7). */
typedef enum
{
    SX_WIN_KIND_WINDOW = 1,
    SX_WIN_KIND_ELEMENT = 2,
    SX_WIN_KIND_TIMER = 3
} SxWinHandleKind;

/* OPEN-WINDOW flags. */
#define SX_WIN_FLAG_RESIZABLE 0x0001u
#define SX_WIN_FLAG_NO_CLOSE 0x0002u
#define SX_WIN_FLAG_MAXIMISE 0x0004u /* needs RESIZABLE */
#define SX_WIN_FLAG_MINIMISE 0x0008u
#define SX_WIN_FLAG_QUESTION 0x0010u /* the program's question box: over its other window */
#define SX_WIN_FLAG_SYSTEM   0x0020u /* a system question: screen middle, title band of its own */

/* QUERY feature bits. */
#define SX_WIN_FEATURE_WINDOWS  0x0001u
#define SX_WIN_FEATURE_ELEMENTS 0x0002u
#define SX_WIN_FEATURE_TIMERS   0x0004u
#define SX_WIN_FEATURE_DRAWING  0x0008u
#define SX_WIN_FEATURE_MENUS    0x0040u
#define SX_WIN_FEATURE_TEXT     0x0080u
#define SX_WIN_FEATURE_LISTS    0x0100u
#define SX_WIN_FEATURE_EDITS    0x0200u /* clipboard and undo */
#define SX_WIN_FEATURE_PICTURES 0x0400u /* picture elements and 600 SET-PICTURE */

#define SX_WIN_TIMER_REPEAT 0x0001u /* SET-TIMER flag */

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
    int32_t timer_ms;   /* until a timer of the program is due, to call again then; -1: none */
} SxWinWait;

typedef struct SxWinService SxWinService;

/** @brief Whether a colour field can be shown: a theme role or an exact colour. A GKS index
 *         is refused, as there is no GKS colour table. */
bool sx_win_colour_ok(uint32_t v);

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
 * @brief Is a program waiting for an event now (its thread is in sx_win_wait)? Any thread.
 * @param w The service.
 * @param owner The program's number.
 * @return true while it waits; false also when there is no such program.
 */
bool sx_win_waiting(SxWinService *w, uint32_t owner);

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

/** The clipboard, UTF-8; both are called on the UI thread without the service's lock. */
typedef struct
{
    void *context;
    bool (*put)(void *context, const char *utf8);
    char *(*get)(void *context); /* SDL_free it; NULL or "" when there is no text */
} SxWinClipboard;

/** @brief The clipboard to use (copied); without one it is empty and takes nothing. */
void sx_win_set_clipboard(SxWinService *w, const SxWinClipboard *clipboard);

/** @brief Whether the clipboard has text now, for property SX_WIN_PROP_EDITS. */
void sx_win_clipboard_has(SxWinService *w, bool has);

/** @brief Do the edits programs queued with EDIT-TEXT. */
void sx_win_run_edits(SxWinService *w);

/**
 * @brief What wakes the desktop loop when a call changed what may be shown (a drawing batch, a
 *        new window, ...). Called on the program's side, without the lock, at most once until
 *        the desktop says it has woken (sx_win_woken).
 * @param wake NULL: nothing is woken.
 */
void sx_win_set_wake(SxWinService *w, void (*wake)(void *context), void *context);

/** @brief The desktop loop makes its round now: the next change wakes it again. UI thread. */
void sx_win_woken(SxWinService *w);

/**
 * @brief The part of a drawing area's picture that its last texture upload sent. UI thread.
 * @return false: no picture for that area, or nothing uploaded yet.
 */
bool sx_win_picture_upload(SxWinService *w, uint32_t area, SDL_Rect *out);

/** @brief The desktop's size in pixels, for QUERY. */
void sx_win_set_screen(SxWinService *w, int width, int height);

/** A window a program opened, for the desktop to show. */
typedef struct
{
    uint32_t handle;
    uint32_t owner; /* the number of the program that opened it */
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

/** What a program changed about a window that is on screen. */
typedef struct
{
    uint32_t handle;
    int wm_id;
    bool title_changed;
    char title[SX_WM_TITLE_MAX + 1];
    bool moved; /* to x, y with content w, h */
    int x;
    int y;
    int w;
    int h;
    bool shown_changed;
    bool shown;
} SxWinChange;

/** @brief The next window on screen with changes to carry out; false when none. */
bool sx_win_next_change(SxWinService *w, SxWinChange *out);

/** @brief The content size a program window has on screen: a RESIZE event when it is new. */
void sx_win_resized(SxWinService *w, uint32_t window, int width, int height);

/** @brief The program window with the keyboard, 0 when none: FOCUS events when it is new. */
void sx_win_focus(SxWinService *w, uint32_t window);

/**
 * @brief A key for a program window.
 * @param key SxWinKey, or 0 when there is a character.
 * @param character ISO 8859-1, control characters included; 0 when there is a key code.
 * @param modifiers SX_WIN_MOD_ bits.
 * A clipboard or undo key does its edit here, after the queued ones.
 */
void sx_win_key(SxWinService *w, uint32_t window, uint16_t key, uint16_t character,
                uint16_t modifiers);

/**
 * @brief The mouse in a program window's content.
 * @param kind SX_WIN_EV_MOUSE_DOWN, _UP or _MOVE.
 * @param buttons SX_WIN_BUTTON_ and SX_WIN_MOD_ bits.
 */
void sx_win_mouse(SxWinService *w, uint32_t window, SxWinEventKind kind, int x, int y,
                  uint16_t buttons);

/**
 * @brief A left press in a program window's content at x, y, after its sx_win_mouse: a button
 *        or menu item gives CLICK, a text or list is worked by it (design section 18).
 * @param clicks 2 for the second press of a double press.
 * @param modifiers SX_WIN_MOD_ bits.
 */
void sx_win_click(SxWinService *w, uint32_t window, int x, int y, int clicks,
                  uint16_t modifiers);

/** @brief The mouse wheel over a program window's content; steps above 0: away from the user. */
void sx_win_wheel(SxWinService *w, uint32_t window, int x, int y, int steps);

/** @brief The number of the program that opened a window; 0 when there is no such window. */
uint32_t sx_win_owner(SxWinService *w, uint32_t window);

/** @brief The close box of a program window was clicked: a CLOSE event for its program. */
void sx_win_close_box(SxWinService *w, uint32_t window);

/**
 * @brief Whether a program said no to a CLOSE (REFUSE-CLOSE) since this was last asked; the
 *        answer is taken, so a second call answers false.
 * @param owner The program's number.
 * @return true once after each REFUSE-CLOSE.
 */
bool sx_win_take_refused(SxWinService *w, uint32_t owner);

/**
 * @brief Draw a program window's elements in its content rectangle. Much drawing at once is
 *        brought on the screen over several calls.
 * Before r is destroyed sx_win_forget_renderer or sx_win_destroy is called.
 */
void sx_win_draw(SDL_Renderer *r, SxWinService *w, uint32_t window, SxRect content);

/** @brief Let go of what is kept in a renderer. */
void sx_win_forget_renderer(SxWinService *w);

/** @brief Free the pictures of drawing areas that are gone. */
void sx_win_sweep_pictures(SxWinService *w);

/** @brief Handles in use (tests). */
size_t sx_win_count(SxWinService *w);

/**
 * @brief The elements of a window whose text does not show whole: a label or button narrower
 *        than its text, a wrapping label with more lines than rows, a list row wider than the
 *        list, or any of them running past the window's edge.
 * @param w The service.
 * @param window The window's handle.
 * @param out Receives the start of each such text, "; " between them (may be NULL).
 * @param n Room in out.
 * @return How many were found.
 */
size_t sx_win_cut_texts(SxWinService *w, uint32_t window, char *out, size_t n);

/**
 * @brief A window's shown elements as text, for the MCP tool window_read: a first line
 *        "window WxH", then one line an element in the order they were made:
 *        `kind x,y,w,h [disabled] [keyboard] "text"` (x, y in the window's content). Menu
 *        parts: the bar along the top, a menu at its title in the bar, an item at its row in
 *        its menu's box as that box shows when the menu is open; the open menu is marked
 *        "open" in place of "keyboard". A list's rows follow, each
 *        indented, the chosen one marked "> "; a text area's or field's "caret N" and its lines,
 *        each after "  | ". Text is UTF-8, control characters as dots.
 * @param w The service.
 * @param window The window's handle.
 * @param out Receives the text (cut where it is full).
 * @param n Room in out.
 * @return Bytes written; 0 when there is no such window.
 */
size_t sx_win_read(SxWinService *w, uint32_t window, char *out, size_t n);

#endif /* WINCALL_H */
