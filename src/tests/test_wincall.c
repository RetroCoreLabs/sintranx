/*
 * test_wincall.c - MON 175B, the window call (win/wincall.h), against
 * src/docs/window-call-design.md: the block's bytes, functions, ownership, limits, events and
 * the desktop's side. No window is opened.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "cliptext.h"
#include "drawdemo.h"
#include "test.h"
#include "ui.h"
#include "wincall.h"
#include "windemo.h"

/* A program's memory: the block at BLOCK (not 0, so a mixed-up address shows), text at TEXT. */
#define BLOCK 64u
#define TEXT  512u

typedef struct
{
    SxWinService *w;
    uint32_t owner;
    uint8_t bytes[TEXT + SX_WIN_TEXT_MAX + 64];
    SxWinNativeMemory native;
    SxWinMemory mem;
    SxWinWait wait;
} Prog;

static void prog_init(Prog *p, SxWinService *w, uint32_t owner)
{
    memset(p, 0, sizeof *p);
    p->w = w;
    p->owner = owner;
    p->native.base = p->bytes;
    p->native.size = sizeof p->bytes;
    p->mem = sx_win_native_memory(&p->native);
    CHECK(sx_win_add_program(w, owner) == SX_WIN_OK);
}

static uint8_t *at(Prog *p, size_t offset)
{
    return &p->bytes[BLOCK + offset];
}

static void start(Prog *p, uint16_t function, uint32_t size)
{
    memset(at(p, 0), 0, SX_WIN_BLOCK_MAX);
    sx_win_put16(at(p, SX_WB_FUNCTION), function);
    sx_win_put16(at(p, SX_WB_VERSION), 1);
    sx_win_put32(at(p, SX_WB_SIZE), size);
}

static int run(Prog *p)
{
    const int st = sx_win_call(p->w, p->owner, &p->mem, BLOCK, &p->wait);
    if (st != SX_WIN_MUST_WAIT)
    {
        CHECK(sx_win_get16s(at(p, SX_WB_STATUS)) == st);
    }
    return st;
}

static unsigned detail(Prog *p)
{
    return sx_win_get16(at(p, SX_WB_DETAIL));
}

static uint16_t put_text(Prog *p, const char *s)
{
    const size_t n = strlen(s);
    memcpy(&p->bytes[TEXT], s, n);
    return (uint16_t)n;
}

static void fill_open(Prog *p, int w, int h, unsigned flags, const char *title)
{
    start(p, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE);
    sx_win_put16(at(p, SX_WB_OPEN_W), (uint16_t)w);
    sx_win_put16(at(p, SX_WB_OPEN_H), (uint16_t)h);
    sx_win_put16(at(p, SX_WB_OPEN_FLAGS), (uint16_t)flags);
    sx_win_put32(at(p, SX_WB_OPEN_TITLE), TEXT);
    sx_win_put16(at(p, SX_WB_OPEN_TITLE_LEN), put_text(p, title));
}

static uint32_t open_win(Prog *p, const char *title)
{
    fill_open(p, 400, 200, 0, title);
    return (run(p) == SX_WIN_OK) ? sx_win_get32(at(p, SX_WB_OPEN_HANDLE)) : 0;
}

static void fill_element(Prog *p, int kind, uint32_t parent, int x, int y, const char *text)
{
    start(p, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE);
    sx_win_put16(at(p, SX_WB_CREATE_KIND), (uint16_t)kind);
    sx_win_put32(at(p, SX_WB_CREATE_PARENT), parent);
    sx_win_put16(at(p, SX_WB_CREATE_X), (uint16_t)x);
    sx_win_put16(at(p, SX_WB_CREATE_Y), (uint16_t)y);
    sx_win_put32(at(p, SX_WB_CREATE_TEXT), TEXT);
    sx_win_put16(at(p, SX_WB_CREATE_TEXT_LEN), put_text(p, text));
}

static int element(Prog *p, int kind, uint32_t parent, int x, int y, const char *text)
{
    fill_element(p, kind, parent, x, y, text);
    return run(p);
}

static uint32_t made(Prog *p)
{
    return sx_win_get32(at(p, SX_WB_CREATE_HANDLE));
}

static int container(Prog *p, uint32_t parent, int x, int y, int w, int h)
{
    fill_element(p, SX_WIN_CONTAINER, parent, x, y, "");
    sx_win_put16(at(p, SX_WB_CREATE_W), (uint16_t)w);
    sx_win_put16(at(p, SX_WB_CREATE_H), (uint16_t)h);
    return run(p);
}

static int close_win(Prog *p, uint32_t handle)
{
    start(p, SX_WIN_CLOSE_WINDOW, SX_WB_CLOSE_SIZE);
    sx_win_put32(at(p, SX_WB_CLOSE_HANDLE), handle);
    return run(p);
}

static int set_text(Prog *p, uint32_t handle, const char *text)
{
    start(p, SX_WIN_SET_TEXT, SX_WB_SETTEXT_SIZE);
    sx_win_put32(at(p, SX_WB_SETTEXT_HANDLE), handle);
    sx_win_put32(at(p, SX_WB_SETTEXT_TEXT), TEXT);
    sx_win_put16(at(p, SX_WB_SETTEXT_LEN), put_text(p, text));
    return run(p);
}

static void fill_wait(Prog *p, int32_t timeout, uint32_t mask)
{
    start(p, SX_WIN_WAIT_EVENT, SX_WB_WAIT_SIZE);
    sx_win_put32(at(p, SX_WB_WAIT_TIMEOUT), (uint32_t)timeout);
    sx_win_put32(at(p, SX_WB_WAIT_MASK), mask);
}

static int wait_event(Prog *p, int32_t timeout, uint32_t mask)
{
    fill_wait(p, timeout, mask);
    return run(p);
}

static uint8_t *event(Prog *p)
{
    return at(p, SX_WB_WAIT_EVENT);
}

/* The bytes of a block, written out by hand from the design (sections 3, 4 and 8): a program
 * that shares no code with the service fills exactly these. */
static void test_bytes(void)
{
    static const uint8_t OPEN[36] = {
        0x00, 0x40,             /* 0 function 100 octal */
        0x00, 0x01,             /* 2 version */
        0x00, 0x00, 0x00, 0x24, /* 4 size 36 */
        0, 0, 0, 0, 0, 0, 0, 0, /* 8 status, flags, detail, reserved */
        0x01, 0x90,             /* 16 width 400 */
        0x00, 0xC8,             /* 18 height 200 */
        0x00, 0x08,             /* 20 flags: minimise button */
        0, 0,                   /* 22 reserved */
        0x00, 0x00, 0x02, 0x00, /* 24 title address 512 */
        0x00, 0x02,             /* 28 title length */
        0, 0,                   /* 30 reserved */
        0, 0, 0, 0,             /* 32 handle */
    };
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    memcpy(at(&p, 0), OPEN, sizeof OPEN);
    p.bytes[TEXT] = 'H';
    p.bytes[TEXT + 1] = 0xC5; /* A with a ring, ISO 8859-1 */
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(p.bytes[BLOCK + 32] == SX_WIN_KIND_WINDOW); /* the kind is the handle's high byte */
    CHECK(memcmp(at(&p, 0), OPEN, 32) == 0);          /* only the outputs were written */
    SxWinNew n;
    memset(&n, 0, sizeof n);
    CHECK(sx_win_next_new(w, &n));
    CHECK(strcmp(n.title, "H\xC3\x85") == 0 && n.w == 400 && n.h == 200);
    CHECK(n.flags == SX_WIN_FLAG_MINIMISE);
    sx_win_destroy(w);
}

/* QUERY tells the limits that hold and only what is built; HELLO refuses a newer need. */
static void test_query_hello(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    sx_win_set_screen(w, 1600, 1000);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(sx_win_get16(at(&p, 16)) == 1 && sx_win_get16(at(&p, 18)) == 1);
    CHECK(sx_win_get32(at(&p, 20)) == 0x7CF); /* all that is built: bit 10 pictures (section 20) */
    CHECK(sx_win_get16(at(&p, 24)) == 16 && sx_win_get16(at(&p, 26)) == 256);
    CHECK(sx_win_get16(at(&p, 28)) == 64 && sx_win_get16(at(&p, 30)) == 4096);
    CHECK(sx_win_get32(at(&p, 32)) == 65532);
    CHECK(sx_win_get16(at(&p, 36)) == 1600 && sx_win_get16(at(&p, 38)) == 1000);
    start(&p, SX_WIN_HELLO, SX_WB_HELLO_SIZE);
    sx_win_put16(at(&p, SX_WB_HELLO_NEEDED), 1);
    CHECK(run(&p) == SX_WIN_OK);
    sx_win_put16(at(&p, SX_WB_HELLO_NEEDED), 2);
    CHECK(run(&p) == SX_WIN_TOO_OLD && detail(&p) == SX_WB_HELLO_NEEDED);
    sx_win_destroy(w);
}

/* The header's checks, each with its own error (design sections 4, 5 and 11). */
static void test_header(void)
{
    static const uint16_t UNBUILT[] = {2, 0106, 0177, 0213, 0301, 0305, 0400, 0500, 01400, 0xFFFF};
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    for (size_t i = 0; i < sizeof UNBUILT / sizeof UNBUILT[0]; i++)
    {
        start(&p, UNBUILT[i], 64);
        CHECK(run(&p) == SX_WIN_BAD_FUNCTION);
    }
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    sx_win_put16(at(&p, SX_WB_VERSION), 2);
    CHECK(run(&p) == SX_WIN_BAD_VERSION && detail(&p) == SX_WB_VERSION);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE - 2);
    CHECK(run(&p) == SX_WIN_BAD_SIZE && detail(&p) == SX_WB_SIZE);
    start(&p, SX_WIN_QUERY, SX_WIN_BLOCK_MAX + 2);
    CHECK(run(&p) == SX_WIN_BAD_SIZE);
    start(&p, SX_WIN_QUERY, 0);
    CHECK(run(&p) == SX_WIN_BAD_SIZE);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    sx_win_put16(at(&p, SX_WB_FLAGS), 1);
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_FLAGS);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    sx_win_put16(at(&p, SX_WB_RESERVED), 1);
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_RESERVED);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE + 4); /* a newer, longer block: zero is fine */
    CHECK(run(&p) == SX_WIN_OK);
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE + 4);
    *at(&p, SX_WB_QUERY_SIZE + 3) = 1; /* a field this sintranx does not know */
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_QUERY_SIZE + 3);
    /* A good call after a bad one clears the detail. */
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    sx_win_put16(at(&p, SX_WB_DETAIL), 99);
    CHECK(run(&p) == SX_WIN_OK && detail(&p) == 0);
    /* A block, or a part of one, outside the program's memory. */
    const uint32_t end = (uint32_t)sizeof p.bytes;
    CHECK(sx_win_call(w, 1, &p.mem, end, &p.wait) == SX_WIN_BAD_ADDRESS);
    CHECK(sx_win_call(w, 1, &p.mem, 0xFFFFFFFEu, &p.wait) == SX_WIN_BAD_ADDRESS);
    sx_win_put16(&p.bytes[end - 16], SX_WIN_QUERY);
    sx_win_put16(&p.bytes[end - 14], 1);
    sx_win_put32(&p.bytes[end - 12], SX_WB_QUERY_SIZE);
    CHECK(sx_win_call(w, 1, &p.mem, end - 16, &p.wait) == SX_WIN_BAD_ADDRESS);
    sx_win_destroy(w);
}

/* Open, label, button; the desktop shows it; a click on the button is a CLICK event for its
 * program; CLOSE-WINDOW removes it from the screen. */
static void test_slice(void)
{
    SxWinService *w = sx_win_create();
    CHECK(w != NULL);
    Prog p;
    prog_init(&p, w, 7);
    const uint32_t win = open_win(&p, "HELLO");
    CHECK(win != 0);
    CHECK(element(&p, SX_WIN_LABEL, win, 10, 10, "Click me") == SX_WIN_OK);
    CHECK(element(&p, SX_WIN_BUTTON, win, 10, 60, "OK") == SX_WIN_OK);
    const uint32_t button = made(&p);
    CHECK((button >> 24u) == SX_WIN_KIND_ELEMENT);

    SxWinNew n;
    memset(&n, 0, sizeof n);
    CHECK(sx_win_next_new(w, &n) && n.handle == win);
    CHECK(strcmp(n.title, "HELLO") == 0 && n.w == 400 && n.h == 200);
    CHECK(!sx_win_next_new(w, &n)); /* handed out once */
    sx_win_set_shown(w, win, 5);

    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_click(w, win, 200, 150, 1, 0);       /* not on the button */
    sx_win_click(w, win, 10 + 2, 60 + 3, 1, 0); /* on it */
    CHECK(sx_win_wait(w, 7, 0, 0) == SX_WIN_OK);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_CLICK);
    CHECK(sx_win_get32(event(&p) + SX_WE_WINDOW) == win);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == button);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 2 && sx_win_get16(event(&p) + SX_WE_Y) == 3);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);

    sx_win_close_box(w, win);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_CLOSE);
    CHECK(sx_win_get32(event(&p) + SX_WE_WINDOW) == win);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == 0);

    CHECK(close_win(&p, win) == SX_WIN_OK);
    CHECK(sx_win_next_gone(w) == 5);
    CHECK(sx_win_next_gone(w) == -1);
    CHECK(sx_win_count(w) == 0); /* the label and the button went with it */
    CHECK(close_win(&p, win) == SX_WIN_NO_SUCH_HANDLE && detail(&p) == SX_WB_CLOSE_HANDLE);
    sx_win_destroy(w);
}

/* Elements nest: a button in a container in a container is hit at the sum of the positions,
 * is cut off by its container, and goes with its window. */
static void test_nested(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 3);
    const uint32_t win = open_win(&p, "N");
    CHECK(container(&p, win, 100, 50, 200, 100) == SX_WIN_OK);
    const uint32_t outer = made(&p);
    CHECK(container(&p, outer, 20, 10, 60, 40) == SX_WIN_OK);
    const uint32_t inner = made(&p);
    CHECK(element(&p, SX_WIN_BUTTON, inner, 5, 5, "A long button") == SX_WIN_OK);
    const uint32_t button = made(&p);
    sx_win_click(w, win, 5 + 1, 5 + 1, 1, 0); /* where it would be without the containers */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_click(w, win, 100 + 20 + 5 + 1, 50 + 10 + 5 + 4, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == button);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 1 && sx_win_get16(event(&p) + SX_WE_Y) == 4);
    sx_win_click(w, win, 100 + 20 + 60, 50 + 10 + 5 + 4, 1, 0); /* right of the inner container */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    /* An element made later lies on top. */
    CHECK(element(&p, SX_WIN_BUTTON, win, 120, 60, "Top of the rest") == SX_WIN_OK);
    const uint32_t top = made(&p);
    sx_win_click(w, win, 100 + 20 + 5 + 1, 50 + 10 + 5 + 4, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == top);
    /* Only a window or a container holds others; a container has no text, no natural size. */
    CHECK(element(&p, SX_WIN_LABEL, button, 0, 0, "x") == SX_WIN_WRONG_KIND);
    CHECK(detail(&p) == SX_WB_CREATE_PARENT);
    CHECK(container(&p, win, 0, 0, 0, 10) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_CREATE_W);
    CHECK(element(&p, SX_WIN_CONTAINER, win, 0, 0, "x") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_CREATE_TEXT_LEN);
    CHECK(set_text(&p, inner, "x") == SX_WIN_WRONG_KIND);
    CHECK(close_win(&p, win) == SX_WIN_OK);
    CHECK(sx_win_count(w) == 0);
    sx_win_destroy(w);
}

/* Another program's handle is refused as if it did not exist; an old handle is never taken
 * for the new window in the same slot. */
static void test_ownership(void)
{
    SxWinService *w = sx_win_create();
    Prog one;
    Prog two;
    prog_init(&one, w, 1);
    prog_init(&two, w, 2);
    CHECK(sx_win_add_program(w, 1) == SX_WIN_BAD_ARGUMENT); /* in use */
    CHECK(sx_win_add_program(w, 0) == SX_WIN_BAD_ARGUMENT);
    const uint32_t a = open_win(&one, "A");
    CHECK(element(&two, SX_WIN_LABEL, a, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(close_win(&two, a) == SX_WIN_NO_SUCH_HANDLE);
    CHECK(close_win(&one, a) == SX_WIN_OK);
    const uint32_t b = open_win(&one, "B"); /* the same slot */
    CHECK(b != 0 && b != a && (b & 0xFFFFu) == (a & 0xFFFFu));
    CHECK(element(&one, SX_WIN_LABEL, a, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(element(&one, SX_WIN_LABEL, 0, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(element(&one, SX_WIN_LABEL, b ^ 0x03000000u, 0, 0, "x") == SX_WIN_NO_SUCH_HANDLE);
    CHECK(element(&one, SX_WIN_LABEL, b, 0, 0, "x") == SX_WIN_OK);
    const uint32_t label = made(&one);
    CHECK(close_win(&one, label) == SX_WIN_WRONG_KIND);
    CHECK(set_text(&one, b, "x") == SX_WIN_WRONG_KIND);
    /* A program that was never made known, or has ended, gets no service. */
    sx_win_release_owner(w, 2);
    CHECK(open_win(&two, "G") == 0);
    CHECK(sx_win_get16s(at(&two, SX_WB_STATUS)) == SX_WIN_WOKEN);
    sx_win_destroy(w);
}

/* Fields out of range name their offset; unknown bits and reserved words are refused. */
static void test_arguments(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    fill_open(&p, 10, 200, 0, "small");
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_OPEN_W);
    fill_open(&p, 400, 2001, 0, "tall");
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_OPEN_H);
    fill_open(&p, 400, 200, 0x0040, "unknown flag");
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_OPEN_FLAGS);
    fill_open(&p, 400, 200, SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM, "both");
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_OPEN_FLAGS);
    fill_open(&p, 400, 200, 0, "r");
    sx_win_put16(at(&p, SX_WB_OPEN_RESERVED2), 1);
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_OPEN_RESERVED2);
    fill_open(&p, 400, 200, 0, "t");
    sx_win_put32(at(&p, SX_WB_OPEN_TITLE), (uint32_t)sizeof p.bytes);
    CHECK(run(&p) == SX_WIN_BAD_ADDRESS && detail(&p) == SX_WB_OPEN_TITLE);
    fill_open(&p, 400, 200, 0, "control\x07");
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_OPEN_TITLE);
    CHECK(sx_win_count(w) == 0); /* nothing refused left a window */
    const uint32_t win = open_win(&p, "E");
    /* REFUSE-CLOSE: a window of its own only; seen once by the desktop. */
    start(&p, SX_WIN_REFUSE_CLOSE, SX_WB_REFUSE_SIZE);
    sx_win_put32(at(&p, SX_WB_REFUSE_HANDLE), win + 1);
    CHECK(run(&p) == SX_WIN_NO_SUCH_HANDLE && detail(&p) == SX_WB_REFUSE_HANDLE);
    CHECK(!sx_win_take_refused(w, 1));
    start(&p, SX_WIN_REFUSE_CLOSE, SX_WB_REFUSE_SIZE);
    sx_win_put32(at(&p, SX_WB_REFUSE_HANDLE), win);
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(sx_win_take_refused(w, 1) && !sx_win_take_refused(w, 1));
    CHECK(element(&p, 12, win, 0, 0, "x") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_CREATE_KIND);
    CHECK(element(&p, SX_WIN_LABEL, win, 400, 0, "x") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_CREATE_X);
    CHECK(element(&p, SX_WIN_LABEL, win, 0, -1, "x") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_CREATE_Y);
    CHECK(wait_event(&p, -2, 0) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_WAIT_TIMEOUT);
    CHECK(wait_event(&p, 0, 1) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_WAIT_MASK);
    /* An empty text needs no address. */
    fill_element(&p, SX_WIN_LABEL, win, 0, 0, "");
    sx_win_put32(at(&p, SX_WB_CREATE_TEXT), 0xFFFFFFFFu);
    CHECK(run(&p) == SX_WIN_OK);
    sx_win_destroy(w);
}

/* Each limit is TOO-MANY, named by QUERY's offset of that limit, and is each program's own. */
static void test_limits(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    Prog other;
    prog_init(&p, w, 1);
    prog_init(&other, w, 2);
    for (int i = 0; i < SX_WIN_WINDOWS_EACH; i++)
    {
        CHECK(open_win(&p, "W") != 0);
    }
    CHECK(open_win(&p, "W") == 0); /* the 17th */
    CHECK(sx_win_get16s(at(&p, SX_WB_STATUS)) == SX_WIN_TOO_MANY);
    CHECK(detail(&p) == SX_WB_QUERY_WINDOWS);
    const uint32_t win = open_win(&other, "W"); /* another program still may */
    CHECK(win != 0);
    for (int i = 0; i < SX_WIN_ELEMENTS_EACH; i++)
    {
        CHECK(element(&other, SX_WIN_LABEL, win, 0, 0, "x") == SX_WIN_OK);
    }
    const uint32_t last = made(&other);
    CHECK(element(&other, SX_WIN_LABEL, win, 0, 0, "x") == SX_WIN_TOO_MANY);
    CHECK(detail(&other) == SX_WB_QUERY_ELEMENTS);
    static char big[SX_WIN_TEXT_MAX + 2];
    memset(big, 'A', SX_WIN_TEXT_MAX);
    CHECK(set_text(&other, last, big) == SX_WIN_OK); /* the longest text */
    big[SX_WIN_TEXT_MAX] = 'A';
    CHECK(set_text(&other, last, big) == SX_WIN_TOO_MANY && detail(&other) == SX_WB_QUERY_TEXT);
    for (uint32_t o = 3; o <= SX_WIN_PROGRAMS; o++)
    {
        CHECK(sx_win_add_program(w, o) == SX_WIN_OK);
    }
    CHECK(sx_win_add_program(w, 1000) == SX_WIN_TOO_MANY);
    sx_win_destroy(w);
}

/* Every text change is taken; a natural-size button changes size with its text. */
static void test_set_text(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    CHECK(element(&p, SX_WIN_BUTTON, win, 0, 0, "A") == SX_WIN_OK);
    const uint32_t b = made(&p);
    sx_win_click(w, win, 150, 4, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    CHECK(set_text(&p, b, "A much longer text") == SX_WIN_OK);
    sx_win_click(w, win, 150, 4, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(set_text(&p, b, "") == SX_WIN_OK);
    sx_win_click(w, win, 150, 4, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_destroy(w);
}

/* A program that ends loses everything; its shown windows are closed on screen; a full event
 * queue drops events and the next one delivered says how many. */
static void test_release_and_queue(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 4);
    const uint32_t a = open_win(&p, "A");
    (void)open_win(&p, "B");
    CHECK(element(&p, SX_WIN_BUTTON, a, 0, 0, "GO") == SX_WIN_OK);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    CHECK(sx_win_next_new(w, &n) && n.handle == a);
    sx_win_set_shown(w, a, 11);
    for (int i = 0; i < SX_WIN_QUEUE + 3; i++)
    {
        sx_win_click(w, a, 2, 2, 1, 0);
    }
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK && sx_win_get16(event(&p) + SX_WE_LOST) == 3);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK && sx_win_get16(event(&p) + SX_WE_LOST) == 0);
    sx_win_release_owner(w, 4);
    CHECK(sx_win_count(w) == 0);
    CHECK(sx_win_next_gone(w) == 11); /* only the shown one has a desktop window to close */
    CHECK(sx_win_next_gone(w) == -1);
    sx_win_destroy(w);
}

/* The mask picks the kinds wanted; the others stay queued, in order. */
static void test_mask(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 5);
    const uint32_t a = open_win(&p, "A");
    CHECK(element(&p, SX_WIN_BUTTON, a, 0, 0, "GO") == SX_WIN_OK);
    sx_win_click(w, a, 2, 2, 1, 0);
    sx_win_click(w, a, 3, 2, 1, 0);
    sx_win_close_box(w, a);
    const uint32_t close_only = 1u << SX_WIN_EV_CLOSE;
    CHECK(sx_win_wait(w, 5, close_only, 0) == SX_WIN_OK);
    CHECK(wait_event(&p, 0, close_only) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_CLOSE);
    CHECK(wait_event(&p, 0, close_only) == SX_WIN_NO_EVENT);
    CHECK(sx_win_wait(w, 5, close_only, 10) == SX_WIN_NO_EVENT);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK && sx_win_get16(event(&p) + SX_WE_X) == 2);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK && sx_win_get16(event(&p) + SX_WE_X) == 3);
    sx_win_destroy(w);
}

/* A waiting program is woken by an event from another thread, by sx_win_wake, or by its end. */
typedef struct
{
    SxWinService *w;
    uint32_t win;
} ClickArg;

static int SDLCALL click_later(void *arg)
{
    const ClickArg *a = arg;
    SDL_Delay(50);
    sx_win_close_box(a->w, a->win);
    return 0;
}

static int SDLCALL wake_later(void *arg)
{
    SDL_Delay(50);
    sx_win_wake(arg, 8);
    return 0;
}

static int SDLCALL release_later(void *arg)
{
    SDL_Delay(50);
    sx_win_release_owner(arg, 8);
    return 0;
}

static void test_wait(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 8);
    ClickArg a = {w, open_win(&p, "W")};
    CHECK(wait_event(&p, 700, 4) == SX_WIN_MUST_WAIT); /* sx_win_call itself never waits */
    CHECK(p.wait.timeout_ms == 700 && p.wait.mask == 4);
    SDL_Thread *t = SDL_CreateThread(click_later, "click", &a);
    fill_wait(&p, -1, 0);
    CHECK(sx_win_mon175(w, 8, &p.mem, BLOCK) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_CLOSE);
    CHECK(sx_win_get32(event(&p) + SX_WE_TIME) >= 40);
    SDL_WaitThread(t, NULL);
    fill_wait(&p, 10, 0);
    CHECK(sx_win_mon175(w, 8, &p.mem, BLOCK) == SX_WIN_NO_EVENT); /* time ran out */
    CHECK(sx_win_get16s(at(&p, SX_WB_STATUS)) == SX_WIN_NO_EVENT);
    t = SDL_CreateThread(wake_later, "wake", w);
    fill_wait(&p, 5000, 0);
    CHECK(sx_win_mon175(w, 8, &p.mem, BLOCK) == SX_WIN_WOKEN);
    CHECK(sx_win_get16s(at(&p, SX_WB_STATUS)) == SX_WIN_WOKEN);
    SDL_WaitThread(t, NULL);
    t = SDL_CreateThread(release_later, "release", w);
    fill_wait(&p, -1, 0);
    CHECK(sx_win_mon175(w, 8, &p.mem, BLOCK) == SX_WIN_WOKEN);
    SDL_WaitThread(t, NULL);
    sx_win_destroy(w);
}

/* Wait up to two seconds for cond. */
#define WAIT_FOR(cond)                                                                         \
    do                                                                                         \
    {                                                                                          \
        const Uint64 end_ = SDL_GetTicks() + 2000;                                             \
        while (!(cond) && SDL_GetTicks() < end_)                                               \
        {                                                                                      \
            SDL_Delay(5);                                                                      \
        }                                                                                      \
    } while (0)

/* The native subsystem with the demo in it, and one started. */
static SxSubsystems *demo_up(SxProcTable *procs, uint32_t *number)
{
    char why[256] = "";
    SxSubsystems *ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_add(ss, sx_native_subsystem(), why, sizeof why) == 0);
    CHECK(sx_native_add(ss, sx_windemo_program(), NULL) == 0);
    sx_subsystems_set_procs(ss, procs);
    const SxProgramWhere where = {.user = "GUEST"};
    *number = sx_program_start(ss, &where, "Window demo", "", why, sizeof why);
    CHECK(*number != 0);
    return ss;
}

/* The demo program, on its thread, as the desktop sees it: its window appears, two clicks on
 * "Click me" are counted, "Close" closes the window and ends the program. */
static void test_demo(void)
{
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(NULL);
    SxProcTable *procs = sx_procs_create(w, tasks, NULL);
    uint32_t number = 0;
    SxSubsystems *ss = demo_up(procs, &number);
    const SxWinDemo *d = sx_native_instance(ss, number);
    CHECK(d != NULL);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    WAIT_FOR(sx_win_next_new(w, &n));
    CHECK(n.handle != 0 && n.w == SX_WINDEMO_W && n.h == SX_WINDEMO_H);
    CHECK(n.flags == SX_WIN_FLAG_MINIMISE);
    WAIT_FOR(sx_win_count(w) == 4); /* the window, the label, two buttons */
    CHECK(sx_win_count(w) == 4);
    sx_win_set_shown(w, n.handle, 3);
    sx_win_click(w, n.handle, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2, 1, 0);
    sx_win_click(w, n.handle, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2, 1, 0);
    WAIT_FOR(sx_windemo_clicks(d) == 2);
    CHECK(sx_windemo_clicks(d) == 2);
    sx_win_click(w, n.handle, SX_WINDEMO_CLOSE_X + 2, SX_WINDEMO_CLOSE_Y + 2, 1, 0);
    WAIT_FOR(!sx_program_running(ss, number));
    CHECK(!sx_program_running(ss, number));
    CHECK(sx_win_next_gone(w) == 3);
    CHECK(sx_win_count(w) == 0);
    sx_programs_reap(ss, false);
    CHECK(sx_procs_count(procs) == 0);
    sx_subsystems_destroy(ss);
    sx_procs_destroy(procs);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
}

/* True when the pixel has a colour. */
static bool pixel(SDL_Surface *on, int x, int y, SxColour c)
{
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    return SDL_ReadSurfacePixel(on, x, y, &r, &g, &b, NULL) && r == c.r && g == c.g && b == c.b;
}

/* The drawing demo: it draws and waits, its drawing area follows the window, the close box ends
 * it. A pixel of its star, hole included (even-odd), in a square of 420 pixels at the left. */
static void test_drawing_demo(void)
{
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(NULL);
    SxProcTable *procs = sx_procs_create(w, tasks, NULL);
    char why[256] = "";
    SxSubsystems *ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_add(ss, sx_native_subsystem(), why, sizeof why) == 0);
    CHECK(sx_native_add(ss, sx_drawdemo_program(), NULL) == 0);
    sx_subsystems_set_procs(ss, procs);
    const SxProgramWhere where = {.user = "GUEST"};
    const uint32_t number = sx_program_start(ss, &where, "Drawing demo", "", why, sizeof why);
    CHECK(number != 0);
    WAIT_FOR(sx_win_waiting(w, number));
    SxWinNew n;
    memset(&n, 0, sizeof n);
    CHECK(sx_win_next_new(w, &n) && n.w == SX_DRAWDEMO_W && n.h == SX_DRAWDEMO_H);
    sx_win_set_shown(w, n.handle, 3);
    SDL_Surface *on = SDL_CreateSurface(SX_DRAWDEMO_W, SX_DRAWDEMO_H, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(on);
    sx_win_draw(r, w, n.handle, (SxRect){0, 0, SX_DRAWDEMO_W, SX_DRAWDEMO_H});
    (void)SDL_FlushRenderer(r);
    /* 0.75,0.9 and 0.75,0.75 of 0 to 419, upwards: 314,42 and 314,105 */
    CHECK(pixel(on, 314, 42, (SxColour){0xD0, 0x40, 0x40}));
    CHECK(pixel(on, 314, 105, sx_ui_default_theme()->background));
    sx_win_resized(w, n.handle, 210, 210);
    WAIT_FOR(sx_win_waiting(w, number));
    sx_win_close_box(w, n.handle);
    WAIT_FOR(!sx_program_running(ss, number));
    CHECK(!sx_program_running(ss, number));
    sx_win_forget_renderer(w);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(on);
    sx_programs_reap(ss, true);
    CHECK(sx_win_count(w) == 0);
    sx_subsystems_destroy(ss);
    sx_procs_destroy(procs);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
}

/* Stopping the demo while it waits (with no time limit) ends it and frees all it held. */
static void test_demo_stop(void)
{
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(NULL);
    SxProcTable *procs = sx_procs_create(w, tasks, NULL);
    uint32_t number = 0;
    SxSubsystems *ss = demo_up(procs, &number);
    WAIT_FOR(sx_win_count(w) == 4);
    const Uint64 t0 = SDL_GetTicks();
    CHECK(sx_program_stop(ss, number) == 0); /* by its number */
    sx_programs_reap(ss, true);
    CHECK(SDL_GetTicks() - t0 < 900); /* woken at once */
    CHECK(sx_win_count(w) == 0);
    CHECK(sx_win_add_program(w, 1) == SX_WIN_OK); /* the first number is forgotten again */
    sx_subsystems_destroy(ss);
    sx_procs_destroy(procs);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
}

/* GET and SET-PROPERTY, SET-TITLE, MOVE-RESIZE and SHOW-HIDE, blocks by offset. */
static int prop(Prog *p, uint16_t function, uint32_t handle, int number, uint32_t value)
{
    start(p, function, SX_WB_PROP_SIZE);
    sx_win_put32(at(p, SX_WB_PROP_HANDLE), handle);
    sx_win_put16(at(p, SX_WB_PROP_NUMBER), (uint16_t)number);
    sx_win_put32(at(p, SX_WB_PROP_VALUE), value);
    return run(p);
}

static uint32_t get_prop(Prog *p, uint32_t handle, int number)
{
    CHECK(prop(p, SX_WIN_GET_PROPERTY, handle, number, 0) == SX_WIN_OK);
    return sx_win_get32(at(p, SX_WB_PROP_VALUE));
}

static void test_properties(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "P");
    CHECK(container(&p, win, 10, 10, 300, 100) == SX_WIN_OK);
    const uint32_t box = made(&p);
    CHECK(element(&p, SX_WIN_BUTTON, box, 5, 5, "GO") == SX_WIN_OK);
    const uint32_t b = made(&p);
    CHECK(get_prop(&p, b, 1) == 1 && get_prop(&p, b, 2) == 1 && get_prop(&p, b, 3) == 5);
    CHECK(get_prop(&p, b, 7) == 0x01000004u && get_prop(&p, b, 8) == 0x01000003u);
    const uint32_t natural = get_prop(&p, b, 5);
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, 5, 150) == SX_WIN_OK && get_prop(&p, b, 5) == 150);
    CHECK(set_text(&p, b, "LONGER") == SX_WIN_OK && get_prop(&p, b, 5) == 150); /* fixed now */
    CHECK(set_text(&p, b, "GO") == SX_WIN_OK);
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, 5, 0) == SX_WIN_OK && get_prop(&p, b, 5) == natural);
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, 3, 50) == SX_WIN_OK);
    sx_win_click(w, win, 10 + 5 + 1, 10 + 5 + 1, 1, 0); /* where it was */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_click(w, win, 10 + 50 + 1, 10 + 5 + 1, 1, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    for (int number = 1; number <= 2; number++) /* hidden or disabled, itself or its container */
    {
        const uint32_t which[] = {b, box};
        for (size_t i = 0; i < 2; i++)
        {
            CHECK(prop(&p, SX_WIN_SET_PROPERTY, which[i], number, 0) == SX_WIN_OK);
            sx_win_click(w, win, 10 + 50 + 1, 10 + 5 + 1, 1, 0);
            CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
            CHECK(prop(&p, SX_WIN_SET_PROPERTY, which[i], number, 1) == SX_WIN_OK);
            sx_win_click(w, win, 10 + 50 + 1, 10 + 5 + 1, 1, 0);
            CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
        }
    }
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, 7, 0x03FF8000u) == SX_WIN_OK);
    CHECK(get_prop(&p, b, 7) == 0x03FF8000u);
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, 8, 0) == SX_WIN_OK); /* no background */
    static const struct
    {
        int number;
        uint32_t value;
    } BAD[] = {{1, 2}, {2, 2}, {3, 300}, {4, 100}, {5, 2001}, {6, 2001}, {7, 0}, {7, 0x02000001u},
               {7, 0x0100000Au}, {8, 0x01000000u}};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        const uint32_t before = get_prop(&p, b, BAD[i].number);
        CHECK(prop(&p, SX_WIN_SET_PROPERTY, b, BAD[i].number, BAD[i].value) ==
              SX_WIN_BAD_ARGUMENT);
        CHECK(detail(&p) == SX_WB_PROP_VALUE);
        CHECK(get_prop(&p, b, BAD[i].number) == before); /* refused: nothing changed */
    }
    CHECK(prop(&p, SX_WIN_SET_PROPERTY, box, 5, 0) == SX_WIN_BAD_ARGUMENT);
    CHECK(prop(&p, SX_WIN_GET_PROPERTY, b, 9, 0) == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_PROP_NUMBER);
    CHECK(prop(&p, SX_WIN_GET_PROPERTY, win, 1, 0) == SX_WIN_WRONG_KIND);
    sx_win_destroy(w);
}

/* DESTROY-ELEMENT takes what is inside; GET-TEXT never cuts. */
static void test_destroy_and_get_text(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "D");
    CHECK(container(&p, win, 0, 0, 100, 100) == SX_WIN_OK);
    const uint32_t outer = made(&p);
    CHECK(container(&p, outer, 0, 0, 50, 50) == SX_WIN_OK);
    const uint32_t inner = made(&p);
    CHECK(element(&p, SX_WIN_LABEL, inner, 0, 0, "deep") == SX_WIN_OK);
    const uint32_t deep = made(&p);
    CHECK(element(&p, SX_WIN_LABEL, win, 0, 0, "stays\xE6") == SX_WIN_OK);
    const uint32_t stays = made(&p);
    start(&p, SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE);
    sx_win_put32(at(&p, SX_WB_DESTROY_HANDLE), outer);
    CHECK(run(&p) == SX_WIN_OK && sx_win_count(w) == 2);
    CHECK(set_text(&p, deep, "x") == SX_WIN_NO_SUCH_HANDLE);
    start(&p, SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE);
    sx_win_put32(at(&p, SX_WB_DESTROY_HANDLE), win);
    CHECK(run(&p) == SX_WIN_WRONG_KIND);

    start(&p, SX_WIN_GET_TEXT, SX_WB_GETTEXT_SIZE); /* no room: the length only */
    sx_win_put32(at(&p, SX_WB_GETTEXT_HANDLE), stays);
    CHECK(run(&p) == SX_WIN_OK && sx_win_get16(at(&p, SX_WB_GETTEXT_LEN)) == 6);
    memset(&p.bytes[TEXT], '.', 8);
    sx_win_put32(at(&p, SX_WB_GETTEXT_TO), TEXT);
    sx_win_put16(at(&p, SX_WB_GETTEXT_ROOM), 5);
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_GETTEXT_ROOM);
    CHECK(p.bytes[TEXT] == '.');
    sx_win_put16(at(&p, SX_WB_GETTEXT_ROOM), 6);
    CHECK(run(&p) == SX_WIN_OK && memcmp(&p.bytes[TEXT], "stays\xE6..", 8) == 0);
    sx_win_put32(at(&p, SX_WB_GETTEXT_TO), (uint32_t)sizeof p.bytes - 2);
    CHECK(run(&p) == SX_WIN_BAD_ADDRESS && detail(&p) == SX_WB_GETTEXT_TO);
    sx_win_destroy(w);
}

/* What a program changes about its window reaches the desktop once; what the desktop does to
 * it reaches the program as RESIZE. */
static void test_window_changes(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    fill_open(&p, 400, 200, 0x0004, "x");
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_OPEN_FLAGS); /* needs resizable */
    fill_open(&p, 400, 200, 0x0005, "old");
    CHECK(run(&p) == SX_WIN_OK);
    const uint32_t win = sx_win_get32(at(&p, SX_WB_OPEN_HANDLE));
    SxWinNew n;
    SxWinChange c;
    memset(&n, 0, sizeof n);
    memset(&c, 0, sizeof c);
    CHECK(sx_win_next_new(w, &n) && n.flags == 0x0005);
    start(&p, SX_WIN_SET_TITLE, SX_WB_TITLE_SIZE);
    sx_win_put32(at(&p, SX_WB_TITLE_WINDOW), win);
    sx_win_put32(at(&p, SX_WB_TITLE_TEXT), TEXT);
    sx_win_put16(at(&p, SX_WB_TITLE_LEN), put_text(&p, "new"));
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(!sx_win_next_change(w, &c)); /* not on screen yet: kept */
    sx_win_set_shown(w, win, 5);
    CHECK(sx_win_next_change(w, &c) && c.handle == win && c.wm_id == 5);
    CHECK(c.title_changed && strcmp(c.title, "new") == 0 && !c.moved && !c.shown_changed);
    CHECK(!sx_win_next_change(w, &c)); /* once */
    start(&p, SX_WIN_MOVE_RESIZE, SX_WB_MOVE_SIZE);
    sx_win_put32(at(&p, SX_WB_MOVE_WINDOW), win);
    sx_win_put16(at(&p, SX_WB_MOVE_X), (uint16_t)-20);
    sx_win_put16(at(&p, SX_WB_MOVE_Y), 40);
    sx_win_put16(at(&p, SX_WB_MOVE_W), 500);
    sx_win_put16(at(&p, SX_WB_MOVE_H), 31);
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_MOVE_H);
    sx_win_put16(at(&p, SX_WB_MOVE_H), 300);
    CHECK(run(&p) == SX_WIN_OK);
    sx_win_resized(w, win, 400, 200); /* the desktop has not carried it out yet */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    start(&p, SX_WIN_SHOW_HIDE, SX_WB_SHOW_SIZE);
    sx_win_put32(at(&p, SX_WB_SHOW_WINDOW), win);
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(sx_win_next_change(w, &c) && c.moved && c.x == -20 && c.y == 40);
    CHECK(c.w == 500 && c.h == 300 && c.shown_changed && !c.shown && !c.title_changed);
    sx_win_resized(w, win, 500, 300); /* as asked: no event */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_resized(w, win, 510, 310); /* the user drags its edge */
    sx_win_resized(w, win, 520, 320);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_RESIZE);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 520 && sx_win_get16(event(&p) + SX_WE_Y) == 320);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT); /* only the latest */
    start(&p, SX_WIN_SHOW_HIDE, SX_WB_SHOW_SIZE);
    sx_win_put32(at(&p, SX_WB_SHOW_WINDOW), win);
    sx_win_put16(at(&p, SX_WB_SHOW_SHOWN), 2);
    CHECK(run(&p) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_SHOW_SHOWN);
    sx_win_destroy(w);
}

/* Keys, mouse and focus reach the program that owns the window. */
static void test_input(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    Prog other;
    prog_init(&p, w, 1);
    prog_init(&other, w, 2);
    const uint32_t win = open_win(&p, "I");
    const uint32_t theirs = open_win(&other, "O");
    CHECK(element(&p, SX_WIN_LABEL, win, 10, 20, "L") == SX_WIN_OK);
    const uint32_t label = made(&p);
    sx_win_focus(w, win);
    sx_win_focus(w, win); /* not new */
    sx_win_focus(w, theirs);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_FOCUS_IN);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_FOCUS_OUT);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    CHECK(wait_event(&other, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get32(event(&other) + SX_WE_WINDOW) == theirs);
    sx_win_key(w, win, 0, 0xE6, SX_WIN_MOD_SHIFT);
    sx_win_key(w, win, SX_WIN_KEY_F1, 0, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_KEY);
    CHECK(sx_win_get16(event(&p) + SX_WE_KEY) == 0);
    CHECK(sx_win_get16(event(&p) + SX_WE_CHARACTER) == 0xE6);
    CHECK(sx_win_get16(event(&p) + SX_WE_BUTTONS) == SX_WIN_MOD_SHIFT);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK && sx_win_get16(event(&p) + SX_WE_KEY) == 21);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_DOWN, 13, 24, SX_WIN_BUTTON_RIGHT);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_MOVE, 14, 24, 0);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_MOVE, 300, 150, 0);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_UP, 300, 150, 0);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_MOUSE_DOWN);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == label);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 3 && sx_win_get16(event(&p) + SX_WE_Y) == 4);
    CHECK(sx_win_get16(event(&p) + SX_WE_BUTTONS) == SX_WIN_BUTTON_RIGHT);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_MOUSE_MOVE);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == 0);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 300);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_MOUSE_UP);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_UP, 0, 0, 0);
    sx_win_close_box(w, win);
    start(&p, SX_WIN_FLUSH_EVENTS, SX_WB_FLUSH_SIZE);
    sx_win_put32(at(&p, SX_WB_FLUSH_MASK), 1u << SX_WIN_EV_MOUSE_UP);
    CHECK(run(&p) == SX_WIN_OK);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_CLOSE);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_destroy(w);
}

static int timer_set(Prog *p, uint32_t ms, uint16_t flags)
{
    start(p, SX_WIN_SET_TIMER, SX_WB_TIMER_SIZE);
    sx_win_put32(at(p, SX_WB_TIMER_MS), ms);
    sx_win_put16(at(p, SX_WB_TIMER_FLAGS), flags);
    return run(p);
}

static int timer_cancel(Prog *p, uint32_t handle)
{
    start(p, SX_WIN_CANCEL_TIMER, SX_WB_CANCEL_SIZE);
    sx_win_put32(at(p, SX_WB_CANCEL_HANDLE), handle);
    return run(p);
}

/* One wait serves timers too: a timer ends a wait with no limit, once or again and again. */
static void test_timers(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    CHECK(timer_set(&p, 0, 0) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_TIMER_MS);
    CHECK(timer_set(&p, 5, 2) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_TIMER_FLAGS);
    CHECK(timer_set(&p, 60, 0) == SX_WIN_OK);
    const uint32_t once = sx_win_get32(at(&p, SX_WB_TIMER_HANDLE));
    CHECK((once >> 24u) == SX_WIN_KIND_TIMER);
    CHECK(wait_event(&p, -1, 0) == SX_WIN_MUST_WAIT);
    CHECK(p.wait.timer_ms >= 0 && p.wait.timer_ms <= 60);
    const Uint64 t0 = SDL_GetTicks();
    fill_wait(&p, -1, 0);
    CHECK(sx_win_mon175(w, 1, &p.mem, BLOCK) == SX_WIN_OK);
    CHECK(SDL_GetTicks() - t0 >= 40);
    CHECK(sx_win_get16(event(&p) + SX_WE_KIND) == SX_WIN_EV_TIMER);
    CHECK(sx_win_get32(event(&p) + SX_WE_VALUE) == once);
    CHECK(timer_cancel(&p, once) == SX_WIN_NO_SUCH_HANDLE); /* it was for one time */
    CHECK(timer_set(&p, 20, SX_WIN_TIMER_REPEAT) == SX_WIN_OK);
    const uint32_t beat = sx_win_get32(at(&p, SX_WB_TIMER_HANDLE));
    CHECK(beat != once);
    for (int i = 0; i < 3; i++)
    {
        fill_wait(&p, 2000, 0);
        CHECK(sx_win_mon175(w, 1, &p.mem, BLOCK) == SX_WIN_OK);
        CHECK(sx_win_get32(event(&p) + SX_WE_VALUE) == beat);
    }
    SDL_Delay(70); /* due more than once: one event waits */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    SDL_Delay(30);
    CHECK(sx_win_wait(w, 1, 0, 0) == SX_WIN_OK); /* queued */
    CHECK(timer_cancel(&p, beat) == SX_WIN_OK);  /* its event goes with it */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    for (int i = 0; i < SX_WIN_TIMERS_EACH; i++)
    {
        CHECK(timer_set(&p, 100000, 0) == SX_WIN_OK);
    }
    CHECK(timer_set(&p, 100000, 0) == SX_WIN_TOO_MANY);
    CHECK(timer_cancel(&p, open_win(&p, "T")) == SX_WIN_WRONG_KIND);
    sx_win_destroy(w);
}

/* ---- menus, text elements and lists (design section 18) ---- */

static uint32_t make(Prog *p, int kind, uint32_t parent, int x, int y, int w, int h,
                     const char *text)
{
    fill_element(p, kind, parent, x, y, text);
    sx_win_put16(at(p, SX_WB_CREATE_W), (uint16_t)w);
    sx_win_put16(at(p, SX_WB_CREATE_H), (uint16_t)h);
    return (run(p) == SX_WIN_OK) ? made(p) : 0;
}

static int set_prop(Prog *p, uint32_t h, int number, uint32_t value)
{
    return prop(p, SX_WIN_SET_PROPERTY, h, number, value);
}

static int replace(Prog *p, uint32_t h, uint32_t from, uint32_t to, const char *text)
{
    start(p, SX_WIN_REPLACE_TEXT, SX_WB_REPLACE_SIZE);
    sx_win_put32(at(p, SX_WB_REPLACE_HANDLE), h);
    sx_win_put32(at(p, SX_WB_REPLACE_START), from);
    sx_win_put32(at(p, SX_WB_REPLACE_END), to);
    sx_win_put32(at(p, SX_WB_REPLACE_TEXT), TEXT);
    sx_win_put16(at(p, SX_WB_REPLACE_LEN), put_text(p, text));
    return run(p);
}

static int read_text(Prog *p, uint32_t h, uint32_t from, int wanted)
{
    start(p, SX_WIN_READ_TEXT, SX_WB_READ_SIZE);
    sx_win_put32(at(p, SX_WB_READ_HANDLE), h);
    sx_win_put32(at(p, SX_WB_READ_START), from);
    sx_win_put32(at(p, SX_WB_READ_TO), TEXT);
    sx_win_put16(at(p, SX_WB_READ_WANTED), (uint16_t)wanted);
    return run(p);
}

/* The element's whole text is `want`. */
static bool text_is(Prog *p, uint32_t h, const char *want)
{
    const size_t n = strlen(want);
    return read_text(p, h, 0, SX_WIN_TEXT_MAX) == SX_WIN_OK &&
           sx_win_get16(at(p, SX_WB_READ_LEN)) == n && memcmp(&p->bytes[TEXT], want, n) == 0 &&
           get_prop(p, h, SX_WIN_PROP_TEXT_LENGTH) == n;
}

static void type(Prog *p, uint32_t win, const char *s)
{
    for (; *s != '\0'; s++)
    {
        sx_win_key(p->w, win, 0, (uint16_t)(unsigned char)*s, 0);
    }
}

static void key(Prog *p, uint32_t win, int code, unsigned mods)
{
    sx_win_key(p->w, win, (uint16_t)code, 0, (uint16_t)mods);
}

/* The next event's kind, 0 none; its value and element are in the block. */
static unsigned next_kind(Prog *p)
{
    return (wait_event(p, 0, 0) == SX_WIN_OK) ? sx_win_get16(event(p) + SX_WE_KIND) : 0;
}

static uint32_t ev_value(Prog *p)
{
    return sx_win_get32(event(p) + SX_WE_VALUE);
}

static uint32_t ev_element(Prog *p)
{
    return sx_win_get32(event(p) + SX_WE_ELEMENT);
}

static void press(Prog *p, uint32_t win, int x, int y, int clicks, unsigned mods)
{
    sx_win_mouse(p->w, win, SX_WIN_EV_MOUSE_DOWN, x, y, (uint16_t)(SX_WIN_BUTTON_LEFT | mods));
    sx_win_click(p->w, win, x, y, clicks, (uint16_t)mods);
}

static void release(Prog *p, uint32_t win, int x, int y)
{
    sx_win_mouse(p->w, win, SX_WIN_EV_MOUSE_UP, x, y, SX_WIN_BUTTON_LEFT);
}

static void test_menu(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "M");
    const uint32_t under = make(&p, SX_WIN_BUTTON, win, 0, 30, 300, 100, "UNDER");
    const uint32_t bar = make(&p, SX_WIN_MENU_BAR, win, 0, 0, 0, 0, "");
    const uint32_t file = make(&p, SX_WIN_MENU, bar, 0, 0, 0, 0, "File");
    const uint32_t edit = make(&p, SX_WIN_MENU, bar, 0, 0, 0, 0, "Edit");
    const uint32_t open = make(&p, SX_WIN_MENU_ITEM, file, 0, 0, 0, 0, "Open");
    const uint32_t save = make(&p, SX_WIN_MENU_ITEM, file, 0, 0, 0, 0, "Save");
    const uint32_t find = make(&p, SX_WIN_MENU_ITEM, edit, 0, 0, 0, 0, "Find");
    CHECK(under != 0 && bar != 0 && file != 0 && edit != 0 && open != 0 && save != 0 && find != 0);
    const int row = (int)get_prop(&p, bar, SX_WIN_PROP_H);
    CHECK(row > 0);
    press(&p, win, 4, row + (row / 2), 1, 0); /* closed: the press is the button's */
    release(&p, win, 4, row + (row / 2));
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN);
    CHECK(next_kind(&p) == SX_WIN_EV_CLICK && ev_element(&p) == under);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_UP);
    press(&p, win, 4, 4, 1, 0); /* opens File: no event, nor its release */
    release(&p, win, 4, 4);
    CHECK(next_kind(&p) == 0);
    press(&p, win, 4, row + row + 2, 1, 0); /* the second item */
    release(&p, win, 4, row + row + 2);
    CHECK(next_kind(&p) == SX_WIN_EV_CLICK && ev_element(&p) == save);
    CHECK(next_kind(&p) == 0);
    press(&p, win, 4, row + (row / 2), 1, 0); /* closed again */
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN && next_kind(&p) == SX_WIN_EV_CLICK);
    release(&p, win, 4, row);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_UP);
    press(&p, win, 4, 4, 1, 0);
    sx_win_key(w, win, 0, 'x', 0); /* taken while a menu is open */
    sx_win_key(w, win, 0, 033, 0); /* ESC closes */
    release(&p, win, 4, 4);
    CHECK(next_kind(&p) == 0);
    sx_win_key(w, win, 0, 033, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY);
    press(&p, win, 4, 4, 1, 0);
    release(&p, win, 4, 4);
    press(&p, win, 4, row + (4 * row), 1, 0); /* outside: only closes, also over the button */
    release(&p, win, 4, row + (4 * row));
    CHECK(next_kind(&p) == 0);
    press(&p, win, 4, row + (row / 2), 1, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN && next_kind(&p) == SX_WIN_EV_CLICK);
    CHECK(ev_element(&p) == under);
    sx_win_destroy(w);
}

static void test_menu_rules(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "M");
    const uint32_t box = make(&p, SX_WIN_CONTAINER, win, 0, 0, 50, 50, "");
    CHECK(element(&p, SX_WIN_MENU_BAR, box, 0, 0, "") == SX_WIN_WRONG_KIND);
    CHECK(element(&p, SX_WIN_MENU_BAR, win, 1, 0, "") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_CREATE_X);
    CHECK(element(&p, SX_WIN_MENU_BAR, win, 0, 0, "t") == SX_WIN_BAD_ARGUMENT);
    const uint32_t bar = make(&p, SX_WIN_MENU_BAR, win, 0, 0, 0, 0, "");
    CHECK(element(&p, SX_WIN_MENU_BAR, win, 0, 0, "") == SX_WIN_TOO_MANY && detail(&p) == 0);
    CHECK(element(&p, SX_WIN_MENU, win, 0, 0, "F") == SX_WIN_WRONG_KIND);
    const uint32_t menu = make(&p, SX_WIN_MENU, bar, 0, 0, 0, 0, "File");
    CHECK(element(&p, SX_WIN_MENU_ITEM, bar, 0, 0, "i") == SX_WIN_WRONG_KIND);
    CHECK(element(&p, SX_WIN_BUTTON, menu, 0, 0, "b") == SX_WIN_WRONG_KIND);
    const uint32_t item = make(&p, SX_WIN_MENU_ITEM, menu, 0, 0, 0, 0, "Save");
    CHECK(set_prop(&p, item, SX_WIN_PROP_X, 3) == SX_WIN_BAD_ARGUMENT);
    CHECK(set_prop(&p, bar, SX_WIN_PROP_W, 3) == SX_WIN_BAD_ARGUMENT);
    const int row = (int)get_prop(&p, bar, SX_WIN_PROP_H);
    CHECK(set_prop(&p, item, SX_WIN_PROP_ENABLED, 0) == SX_WIN_OK);
    press(&p, win, 4, 4, 1, 0);
    press(&p, win, 4, row + 2, 1, 0); /* disabled: nothing, the menu stays */
    CHECK(next_kind(&p) == 0);
    CHECK(set_prop(&p, item, SX_WIN_PROP_ENABLED, 1) == SX_WIN_OK);
    press(&p, win, 4, row + 2, 1, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_CLICK && ev_element(&p) == item);
    CHECK(set_text(&p, item, "Save all") == SX_WIN_OK);
    release(&p, win, 4, 4);
    press(&p, win, 4, 4, 1, 0);
    sx_win_focus(w, win); /* it had none: getting it does not close the menu */
    sx_win_focus(w, 0);   /* the window lost the keyboard */
    release(&p, win, 4, 4);
    CHECK(next_kind(&p) == SX_WIN_EV_FOCUS_IN && next_kind(&p) == SX_WIN_EV_FOCUS_OUT);
    press(&p, win, 4, row + 60, 1, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN && next_kind(&p) == 0); /* it was closed */
    start(&p, SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE);
    sx_win_put32(at(&p, SX_WB_DESTROY_HANDLE), bar);
    CHECK(run(&p) == SX_WIN_OK && sx_win_count(w) == 2); /* menu and item went too */
    sx_win_destroy(w);
}

static void test_text_area(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    CHECK(make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 0, 100, "") == 0);
    CHECK(detail(&p) == SX_WB_CREATE_W);
    CHECK(make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 100, 100, "x") == 0);
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(a != 0 && set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    type(&p, win, "one\rtwo\tx");
    CHECK(text_is(&p, a, "one\ntwo\tx"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && ev_element(&p) == a && ev_value(&p) == 9);
    CHECK(next_kind(&p) == 0); /* only the latest, and no KEY event */
    sx_win_key(w, win, 0, 010, 0);
    sx_win_key(w, win, 0, 010, 0);
    CHECK(text_is(&p, a, "one\ntwo"));
    key(&p, win, SX_WIN_KEY_UP, 0);
    type(&p, win, "!");
    CHECK(text_is(&p, a, "one!\ntwo"));
    key(&p, win, SX_WIN_KEY_HOME, 0);
    key(&p, win, SX_WIN_KEY_DELETE, 0);
    key(&p, win, SX_WIN_KEY_RIGHT, 0);
    type(&p, win, "-");
    CHECK(text_is(&p, a, "n-e!\ntwo"));
    key(&p, win, SX_WIN_KEY_END, 0);
    key(&p, win, SX_WIN_KEY_DELETE, 0); /* joins the lines */
    CHECK(text_is(&p, a, "n-e!two"));
    key(&p, win, SX_WIN_KEY_END, SX_WIN_MOD_CTRL);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 7);
    key(&p, win, SX_WIN_KEY_HOME, SX_WIN_MOD_CTRL);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 0);
    sx_win_key(w, win, 0, 010, 0); /* nothing before it */
    key(&p, win, SX_WIN_KEY_LEFT, 0);
    CHECK(text_is(&p, a, "n-e!two"));
    sx_win_key(w, win, 0, 0xC5, 0); /* ISO 8859-1 */
    CHECK(text_is(&p, a, "\xC5n-e!two"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && next_kind(&p) == 0);
    CHECK(set_prop(&p, a, SX_WIN_PROP_READ_ONLY, 1) == SX_WIN_OK);
    type(&p, win, "zz\b\r");
    key(&p, win, SX_WIN_KEY_DELETE, 0);
    CHECK(text_is(&p, a, "\xC5n-e!two") && next_kind(&p) == 0); /* taken, nothing done */
    sx_win_key(w, win, 0, 023, SX_WIN_MOD_CTRL);                /* Ctrl+S is the program's */
    key(&p, win, SX_WIN_KEY_F1, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY && next_kind(&p) == SX_WIN_EV_KEY);
    sx_win_destroy(w);
}

static void test_text_range(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    const uint32_t l = make(&p, SX_WIN_LABEL, win, 0, 100, 0, 0, "L");
    CHECK(replace(&p, a, 0, 0, "hello\tworld\n") == SX_WIN_OK && next_kind(&p) == 0);
    CHECK(set_prop(&p, a, SX_WIN_PROP_SELECT_START, 0) == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_SELECT_END, 8) == SX_WIN_OK);
    CHECK(replace(&p, a, 0, 5, "HI") == SX_WIN_OK && text_is(&p, a, "HI\tworld\n"));
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 5); /* moved with its text */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 0);
    CHECK(replace(&p, a, 4, 7, "") == SX_WIN_OK && text_is(&p, a, "HI\twd\n"));
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 4); /* it was inside the piece */
    CHECK(replace(&p, a, 0, 7, "x") == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_REPLACE_END);
    CHECK(replace(&p, a, 3, 2, "x") == SX_WIN_BAD_ARGUMENT);
    CHECK(replace(&p, a, 0, 0, "a\rb") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_REPLACE_TEXT);
    CHECK(replace(&p, l, 0, 0, "x") == SX_WIN_WRONG_KIND);
    CHECK(text_is(&p, a, "HI\twd\n"));
    CHECK(read_text(&p, a, 3, 2) == SX_WIN_OK && sx_win_get16(at(&p, SX_WB_READ_LEN)) == 2);
    CHECK(memcmp(&p.bytes[TEXT], "wd", 2) == 0);
    CHECK(read_text(&p, a, 5, 50) == SX_WIN_OK && sx_win_get16(at(&p, SX_WB_READ_LEN)) == 1);
    CHECK(read_text(&p, a, 6, 50) == SX_WIN_OK && sx_win_get16(at(&p, SX_WB_READ_LEN)) == 0);
    CHECK(read_text(&p, a, 7, 1) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_READ_START);
    CHECK(read_text(&p, l, 0, 1) == SX_WIN_WRONG_KIND);
    start(&p, SX_WIN_READ_TEXT, SX_WB_READ_SIZE);
    sx_win_put32(at(&p, SX_WB_READ_HANDLE), a);
    sx_win_put32(at(&p, SX_WB_READ_TO), (uint32_t)sizeof p.bytes);
    sx_win_put16(at(&p, SX_WB_READ_WANTED), 2);
    CHECK(run(&p) == SX_WIN_BAD_ADDRESS && detail(&p) == SX_WB_READ_TO);
    CHECK(set_text(&p, a, "x") == SX_WIN_WRONG_KIND); /* an area goes in pieces */
    CHECK(set_prop(&p, a, SX_WIN_PROP_TEXT_LENGTH, 1) == SX_WIN_BAD_ARGUMENT);
    CHECK(set_prop(&p, a, SX_WIN_PROP_SELECT_START, 7) == SX_WIN_BAD_ARGUMENT);
    CHECK(set_prop(&p, a, SX_WIN_PROP_READ_ONLY, 2) == SX_WIN_BAD_ARGUMENT);
    CHECK(prop(&p, SX_WIN_GET_PROPERTY, l, SX_WIN_PROP_READ_ONLY, 0) == SX_WIN_BAD_ARGUMENT);
    sx_win_destroy(w);
}

static void test_text_select(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    type(&p, win, "abcdef\rxy\rlonger line");
    key(&p, win, SX_WIN_KEY_HOME, SX_WIN_MOD_CTRL);
    key(&p, win, SX_WIN_KEY_RIGHT, 0);
    for (int i = 0; i < 3; i++)
    {
        key(&p, win, SX_WIN_KEY_RIGHT, SX_WIN_MOD_SHIFT);
    }
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 1);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 4);
    type(&p, win, "-"); /* in place of the selection */
    CHECK(text_is(&p, a, "a-ef\nxy\nlonger line"));
    key(&p, win, SX_WIN_KEY_END, SX_WIN_MOD_SHIFT);
    sx_win_key(w, win, 0, 010, 0);
    CHECK(text_is(&p, a, "a-\nxy\nlonger line"));
    key(&p, win, SX_WIN_KEY_END, SX_WIN_MOD_CTRL);
    key(&p, win, SX_WIN_KEY_UP, 0); /* the short line: its end */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 5);
    key(&p, win, SX_WIN_KEY_DOWN, 0); /* back to the column it came from */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 17);
    key(&p, win, SX_WIN_KEY_HOME, SX_WIN_MOD_SHIFT); /* selected backwards */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 17);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 6);
    key(&p, win, SX_WIN_KEY_LEFT, 0); /* a move without shift ends it, at its near end */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 6);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 6);
    key(&p, win, SX_WIN_KEY_PAGE_UP, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 0);
    key(&p, win, SX_WIN_KEY_PAGE_DOWN, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 6);
    sx_win_destroy(w);
}

static void test_text_mouse(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 10, 10, 300, 100, "");
    const SxTheme *t = sx_ui_default_theme();
    const int cw = sx_ui_char_w(t);
    const int row = sx_ui_row_h(t);
    const int x0 = 10 + t->pad;
    CHECK(replace(&p, a, 0, 0, "abcdef\n\txyz\n3\n4\n5\n6\n7\n8\n9") == SX_WIN_OK);
    press(&p, win, x0 + (2 * cw) + 1, 10 + 5, 1, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 2);
    CHECK(get_prop(&p, a, SX_WIN_PROP_KEYBOARD) == 1);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_MOVE, x0 + (4 * cw) + 1, 10 + 5, SX_WIN_BUTTON_LEFT);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 2);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 4);
    release(&p, win, x0, 15);
    sx_win_mouse(w, win, SX_WIN_EV_MOUSE_MOVE, x0, 10 + 5, 0); /* not held: nothing */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 4);
    press(&p, win, x0 + (9 * cw) + 1, 10 + row + 5, 1, SX_WIN_MOD_SHIFT); /* after the x */
    release(&p, win, x0, 15);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 2);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 9);
    press(&p, win, x0 + 280, 10 + 5, 1, 0); /* right of the line: its end */
    release(&p, win, x0, 15);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 6);
    sx_win_wheel(w, win, 20, 20, -1); /* three lines on */
    press(&p, win, x0, 10 + 5, 1, 0);
    release(&p, win, x0, 15);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 14); /* line 4 */
    sx_win_wheel(w, win, 20, 20, 50); /* not above the first */
    press(&p, win, x0, 10 + 5, 1, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 0);
    sx_win_destroy(w);
}

static void test_text_limit(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    char piece[SX_WIN_TEXT_MAX + 1];
    memset(piece, 'a', SX_WIN_TEXT_MAX);
    piece[SX_WIN_TEXT_MAX] = '\0';
    for (uint32_t n = 0; n < SX_WIN_AREA_MAX; n += SX_WIN_TEXT_MAX)
    {
        CHECK(replace(&p, a, n, n, piece) == SX_WIN_OK);
    }
    CHECK(get_prop(&p, a, SX_WIN_PROP_TEXT_LENGTH) == SX_WIN_AREA_MAX);
    CHECK(replace(&p, a, 0, 0, "b") == SX_WIN_TOO_MANY && detail(&p) == 0);
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    type(&p, win, "b");
    CHECK(get_prop(&p, a, SX_WIN_PROP_TEXT_LENGTH) == SX_WIN_AREA_MAX && next_kind(&p) == 0);
    CHECK(replace(&p, a, 0, 1, "b") == SX_WIN_OK); /* the same length */
    CHECK(read_text(&p, a, SX_WIN_AREA_MAX - 2, 9) == SX_WIN_OK);
    CHECK(sx_win_get16(at(&p, SX_WB_READ_LEN)) == 2);
    CHECK(replace(&p, a, 0, SX_WIN_AREA_MAX, "") == SX_WIN_OK && text_is(&p, a, ""));
    sx_win_destroy(w);
}

static void test_text_field(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    CHECK(make(&p, SX_WIN_TEXT_FIELD, win, 0, 0, 0, 0, "") == 0);
    const uint32_t f = make(&p, SX_WIN_TEXT_FIELD, win, 0, 0, 100, 0, "NAME");
    CHECK(f != 0 && text_is(&p, f, "NAME"));
    CHECK(set_prop(&p, f, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    key(&p, win, SX_WIN_KEY_END, 0);
    type(&p, win, ":SYMB");
    CHECK(text_is(&p, f, "NAME:SYMB"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && ev_value(&p) == 9);
    type(&p, win, "\r");
    CHECK(next_kind(&p) == SX_WIN_EV_ENTER && ev_element(&p) == f && ev_value(&p) == 9);
    CHECK(next_kind(&p) == 0 && text_is(&p, f, "NAME:SYMB"));
    CHECK(replace(&p, f, 0, 0, "a\nb") == SX_WIN_BAD_ARGUMENT);
    CHECK(detail(&p) == SX_WB_REPLACE_TEXT);
    CHECK(set_text(&p, f, "NEW") == SX_WIN_OK && text_is(&p, f, "NEW") && next_kind(&p) == 0);
    start(&p, SX_WIN_GET_TEXT, SX_WB_GETTEXT_SIZE);
    sx_win_put32(at(&p, SX_WB_GETTEXT_HANDLE), f);
    sx_win_put32(at(&p, SX_WB_GETTEXT_TO), TEXT);
    sx_win_put16(at(&p, SX_WB_GETTEXT_ROOM), 10);
    CHECK(run(&p) == SX_WIN_OK && memcmp(&p.bytes[TEXT], "NEW", 3) == 0);
    key(&p, win, SX_WIN_KEY_UP, 0); /* taken: one line */
    CHECK(next_kind(&p) == 0);
    sx_win_destroy(w);
}

static void test_keyboard(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    sx_win_key(w, win, 0, 011, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY); /* no element to go to: an ordinary key */
    const uint32_t a = make(&p, SX_WIN_TEXT_FIELD, win, 0, 0, 100, 0, "");
    const uint32_t b = make(&p, SX_WIN_TEXT_AREA, win, 0, 30, 100, 50, "");
    const uint32_t c = make(&p, SX_WIN_LIST, win, 0, 90, 100, 50, "");
    sx_win_key(w, win, 0, 'x', 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY); /* nobody has the keyboard yet */
    sx_win_key(w, win, 0, 011, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_KEYBOARD) == 1);
    sx_win_key(w, win, 0, 011, 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_KEYBOARD) == 0);
    CHECK(get_prop(&p, b, SX_WIN_PROP_KEYBOARD) == 1);
    sx_win_key(w, win, 0, 011, 0); /* typed into the area */
    CHECK(text_is(&p, b, "\t") && get_prop(&p, b, SX_WIN_PROP_KEYBOARD) == 1);
    sx_win_key(w, win, 0, 011, SX_WIN_MOD_CTRL);
    CHECK(get_prop(&p, c, SX_WIN_PROP_KEYBOARD) == 1);
    sx_win_key(w, win, 0, 011, SX_WIN_MOD_SHIFT);
    CHECK(get_prop(&p, b, SX_WIN_PROP_KEYBOARD) == 1);
    CHECK(set_prop(&p, b, SX_WIN_PROP_ENABLED, 0) == SX_WIN_OK);
    CHECK(get_prop(&p, b, SX_WIN_PROP_KEYBOARD) == 0);
    CHECK(set_prop(&p, b, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_BAD_ARGUMENT); /* disabled */
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && next_kind(&p) == 0);
    sx_win_key(w, win, 0, 'x', 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY);
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 0) == SX_WIN_OK);
    sx_win_key(w, win, 0, 'x', 0);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY && text_is(&p, a, ""));
    sx_win_destroy(w);
}

static int insert_row(Prog *p, uint32_t l, uint32_t before, const char *text)
{
    start(p, SX_WIN_INSERT_ROW, SX_WB_ROW_SIZE);
    sx_win_put32(at(p, SX_WB_ROW_HANDLE), l);
    sx_win_put32(at(p, SX_WB_ROW_ROW), before);
    sx_win_put32(at(p, SX_WB_ROW_TEXT), TEXT);
    sx_win_put16(at(p, SX_WB_ROW_LEN), put_text(p, text));
    return run(p);
}

static int remove_rows(Prog *p, uint32_t l, uint32_t first, uint32_t count)
{
    start(p, SX_WIN_REMOVE_ROWS, SX_WB_REMOVE_SIZE);
    sx_win_put32(at(p, SX_WB_REMOVE_HANDLE), l);
    sx_win_put32(at(p, SX_WB_REMOVE_FIRST), first);
    sx_win_put32(at(p, SX_WB_REMOVE_COUNT), count);
    return run(p);
}

static void test_list(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const uint32_t win = open_win(&p, "T");
    const int row = sx_ui_row_h(sx_ui_default_theme());
    CHECK(make(&p, SX_WIN_LIST, win, 0, 0, 100, 0, "") == 0);
    const uint32_t l = make(&p, SX_WIN_LIST, win, 0, 0, 100, 3 * row, "");
    CHECK(get_prop(&p, l, SX_WIN_PROP_VALUE) == SX_WIN_NO_ROW);
    for (uint32_t i = 0; i < 6; i++)
    {
        CHECK(insert_row(&p, l, i, "row") == SX_WIN_OK);
    }
    CHECK(insert_row(&p, l, 7, "row") == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_ROW_ROW);
    CHECK(get_prop(&p, l, SX_WIN_PROP_ROWS) == 6 && next_kind(&p) == 0);
    press(&p, win, 5, row + 2, 1, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN);
    CHECK(next_kind(&p) == SX_WIN_EV_VALUE && ev_element(&p) == l && ev_value(&p) == 1);
    press(&p, win, 5, row + 2, 2, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN);
    CHECK(next_kind(&p) == SX_WIN_EV_ROW && ev_value(&p) == 1 && next_kind(&p) == 0);
    key(&p, win, SX_WIN_KEY_END, 0);
    CHECK(next_kind(&p) == SX_WIN_EV_VALUE && ev_value(&p) == 5);
    key(&p, win, SX_WIN_KEY_DOWN, 0); /* none below: taken, no event */
    CHECK(next_kind(&p) == 0);
    press(&p, win, 5, 2, 1, 0); /* scrolled: the top row shown is row 3 */
    CHECK(next_kind(&p) == SX_WIN_EV_MOUSE_DOWN);
    CHECK(next_kind(&p) == SX_WIN_EV_VALUE && ev_value(&p) == 3);
    type(&p, win, "\r");
    CHECK(next_kind(&p) == SX_WIN_EV_ROW && ev_value(&p) == 3);
    CHECK(insert_row(&p, l, 0, "new") == SX_WIN_OK && get_prop(&p, l, SX_WIN_PROP_VALUE) == 4);
    CHECK(remove_rows(&p, l, 0, 2) == SX_WIN_OK && get_prop(&p, l, SX_WIN_PROP_VALUE) == 2);
    CHECK(remove_rows(&p, l, 2, 1) == SX_WIN_OK);
    CHECK(get_prop(&p, l, SX_WIN_PROP_VALUE) == SX_WIN_NO_ROW);
    CHECK(remove_rows(&p, l, 3, 2) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_REMOVE_COUNT);
    CHECK(get_prop(&p, l, SX_WIN_PROP_ROWS) == 4);
    CHECK(set_prop(&p, l, SX_WIN_PROP_VALUE, 4) == SX_WIN_BAD_ARGUMENT);
    CHECK(set_prop(&p, l, SX_WIN_PROP_VALUE, 0) == SX_WIN_OK && next_kind(&p) == 0);
    for (uint32_t i = 4; i < SX_WIN_ROWS_MAX; i++)
    {
        CHECK(insert_row(&p, l, i, "x") == SX_WIN_OK);
    }
    CHECK(insert_row(&p, l, 0, "x") == SX_WIN_TOO_MANY && detail(&p) == 0);
    sx_win_destroy(w);
}

/* What is drawn, on a surface in memory: the menu over the text, the selection, the chosen row
 * and an element that reaches outside its container. */
static void test_draw(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const SxTheme *t = sx_ui_default_theme();
    const int row = sx_ui_row_h(t);
    const uint32_t win = open_win(&p, "D");
    const uint32_t bar = make(&p, SX_WIN_MENU_BAR, win, 0, 0, 0, 0, "");
    const uint32_t menu = make(&p, SX_WIN_MENU, bar, 0, 0, 0, 0, "File");
    CHECK(make(&p, SX_WIN_MENU_ITEM, menu, 0, 0, 0, 0, "Open") != 0);
    const uint32_t box = make(&p, SX_WIN_CONTAINER, win, 200, row, 100, 60, "");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, box, 0, 0, 180, 100, "");
    const uint32_t l = make(&p, SX_WIN_LIST, win, 0, 100, 150, 2 * row, "");
    CHECK(replace(&p, a, 0, 0, "ab\tcdefghijklmnopq\nx") == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_SELECT_END, 2) == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_SELECT_START, 0) == SX_WIN_OK);
    CHECK(insert_row(&p, l, 0, "one") == SX_WIN_OK && insert_row(&p, l, 1, "two") == SX_WIN_OK);
    CHECK(set_prop(&p, l, SX_WIN_PROP_VALUE, 1) == SX_WIN_OK);
    SDL_Surface *on = SDL_CreateSurface(400, 200, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(on);
    CHECK(on != NULL && r != NULL);
    const SxRect content = {0, 0, 400, 200};
    sx_win_draw(r, w, win, content);
    (void)SDL_FlushRenderer(r);
    CHECK(pixel(on, 390, 2, t->heading));                      /* the bar */
    CHECK(pixel(on, 10, row + 5, t->background));              /* no menu open */
    CHECK(pixel(on, 200 + t->pad, row + row - 2, t->selected)); /* the selected text */
    CHECK(pixel(on, 290, row + 40, t->panel));                 /* the area in its container */
    CHECK(pixel(on, 305, row + 40, t->background));            /* cut by the container */
    CHECK(pixel(on, 140, 100 + row + 10, t->selected));        /* the chosen row */
    press(&p, win, 4, 4, 1, 0);
    sx_win_draw(r, w, win, content);
    (void)SDL_FlushRenderer(r);
    CHECK(pixel(on, 2, 2, t->selected));        /* the open menu's title */
    CHECK(pixel(on, 3, row + 2, t->heading));   /* its box, over what is below */
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(on);
    sx_win_destroy(w);
}

/* 600 SET-PICTURE on a picture element of w x h: pixels at TEXT, length bytes. */
static int set_picture(Prog *p, uint32_t h, uint16_t format, uint32_t length)
{
    start(p, SX_WIN_SET_PICTURE, SX_WB_PICTURE_SIZE);
    sx_win_put32(at(p, SX_WB_PICTURE_ELEMENT), h);
    sx_win_put16(at(p, SX_WB_PICTURE_FORMAT), format);
    sx_win_put32(at(p, SX_WB_PICTURE_ADDRESS), TEXT);
    sx_win_put32(at(p, SX_WB_PICTURE_LENGTH), length);
    return run(p);
}

/* Design section 20: a picture element shows the pixels it was given; A 0 lets what is below
 * show; the size and format are checked. */
static void test_picture(void)
{
    SxWinService *w = sx_win_create();
    Prog p;
    prog_init(&p, w, 1);
    const SxTheme *t = sx_ui_default_theme();
    const uint32_t win = open_win(&p, "P");
    start(&p, SX_WIN_QUERY, SX_WB_QUERY_SIZE);
    CHECK(run(&p) == SX_WIN_OK &&
          (sx_win_get32(at(&p, SX_WB_QUERY_FEATURES)) & SX_WIN_FEATURE_PICTURES) != 0);
    const uint32_t pic = make(&p, SX_WIN_PICTURE, win, 10, 20, 4, 2, "");
    CHECK(pic != 0);
    CHECK(make(&p, SX_WIN_PICTURE, win, 0, 0, SX_WIN_PICTURE_MAX + 1, 2, "") == 0 &&
          detail(&p) == SX_WB_CREATE_W);
    CHECK(make(&p, SX_WIN_PICTURE, win, 0, 0, 2, 2, "x") == 0);   /* no text */
    CHECK(set_prop(&p, pic, SX_WIN_PROP_W, 8) == SX_WIN_BAD_ARGUMENT); /* keeps its size */
    /* Row 0: red, red, A 0, green; row 1: blue x 4. */
    static const uint8_t PIX[32] = {255, 0, 0, 255, 255, 0, 0, 255, 9, 9, 9, 0, 0, 255, 0, 255,
                                    0, 0, 255, 1, 0, 0, 255, 1, 0, 0, 255, 1, 0, 0, 255, 1};
    memcpy(&p.bytes[TEXT], PIX, sizeof PIX);
    CHECK(set_picture(&p, pic, SX_WIN_PICTURE_RGBA, 28) == SX_WIN_BAD_SIZE &&
          detail(&p) == SX_WB_PICTURE_LENGTH);
    CHECK(set_picture(&p, pic, 2, 32) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_PICTURE_FORMAT);
    CHECK(set_picture(&p, win, SX_WIN_PICTURE_RGBA, 32) == SX_WIN_WRONG_KIND);
    CHECK(set_picture(&p, pic, SX_WIN_PICTURE_RGBA, 32) == SX_WIN_OK);
    SDL_Surface *on = SDL_CreateSurface(400, 200, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(on);
    CHECK(on != NULL && r != NULL);
    sx_win_draw(r, w, win, (SxRect){0, 0, 400, 200});
    (void)SDL_FlushRenderer(r);
    CHECK(pixel(on, 10, 20, (SxColour){255, 0, 0}));
    CHECK(pixel(on, 11, 20, (SxColour){255, 0, 0}));
    CHECK(pixel(on, 12, 20, t->background)); /* A 0: not drawn */
    CHECK(pixel(on, 13, 20, (SxColour){0, 255, 0}));
    CHECK(pixel(on, 12, 21, (SxColour){0, 0, 255}));
    CHECK(pixel(on, 14, 20, t->background)); /* outside it */
    char text[1024];
    CHECK(sx_win_read(w, win, text, sizeof text) > 0 && strstr(text, "picture 10,20,4,2") != NULL);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(on);
    sx_win_destroy(w);
}

/* ---- clipboard and undo (design section 18) ---- */

/* A clipboard the test controls. */
typedef struct
{
    char text[8192];
    bool refuses;
    int puts;
    int gets;
    void (*meanwhile)(void *); /* run while the text is on its way */
    void *arg;
} Board;

static bool board_put(void *context, const char *utf8)
{
    Board *b = context;
    b->puts++;
    if (b->meanwhile != NULL)
    {
        b->meanwhile(b->arg);
    }
    if (b->refuses)
    {
        return false;
    }
    (void)snprintf(b->text, sizeof b->text, "%s", utf8);
    return true;
}

static char *board_get(void *context)
{
    Board *b = context;
    b->gets++;
    return SDL_strdup(b->text);
}

static SxWinService *edit_up(Prog *p, Board *b)
{
    SxWinService *w = sx_win_create();
    memset(b, 0, sizeof *b);
    const SxWinClipboard c = {b, board_put, board_get};
    sx_win_set_clipboard(w, &c);
    prog_init(p, w, 1);
    return w;
}

static void ctrl(Prog *p, uint32_t win, char letter)
{
    sx_win_key(p->w, win, 0, (uint16_t)(letter - '@'), SX_WIN_MOD_CTRL);
}

static int edit_text(Prog *p, uint32_t h, unsigned edit)
{
    start(p, SX_WIN_EDIT_TEXT, SX_WB_EDIT_SIZE);
    sx_win_put32(at(p, SX_WB_EDIT_HANDLE), h);
    sx_win_put16(at(p, SX_WB_EDIT_EDIT), (uint16_t)edit);
    return run(p);
}

static void select_text(Prog *p, uint32_t h, uint32_t from, uint32_t to)
{
    CHECK(set_prop(p, h, SX_WIN_PROP_SELECT_START, from) == SX_WIN_OK);
    CHECK(set_prop(p, h, SX_WIN_PROP_SELECT_END, to) == SX_WIN_OK);
}

/* The next event is a refusal, with these; and nothing follows it. */
static bool refused(Prog *p, uint32_t h, unsigned edit, unsigned reason, uint32_t value)
{
    return next_kind(p) == SX_WIN_EV_REFUSED && ev_element(p) == h &&
           sx_win_get16(event(p) + SX_WE_X) == edit &&
           sx_win_get16(event(p) + SX_WE_Y) == reason && ev_value(p) == value &&
           next_kind(p) == 0;
}

static void test_clip_area(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    CHECK(replace(&p, a, 0, 0, "one\ntwo\t\xC5") == SX_WIN_OK);
    ctrl(&p, win, 'C'); /* nothing selected: the clipboard is left alone */
    ctrl(&p, win, 'X');
    CHECK(b.puts == 0 && next_kind(&p) == 0);
    ctrl(&p, win, 'A');
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 9);
    ctrl(&p, win, 'C');
    CHECK(strcmp(b.text, "one\ntwo\t\xC3\x85") == 0 && b.puts == 1);
    CHECK(text_is(&p, a, "one\ntwo\t\xC5") && next_kind(&p) == 0);
    select_text(&p, a, 7, 3);
    ctrl(&p, win, 'X');
    CHECK(strcmp(b.text, "\ntwo") == 0 && text_is(&p, a, "one\t\xC5"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && ev_element(&p) == a && ev_value(&p) == 5);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 3);
    (void)snprintf(b.text, sizeof b.text, "%s", "a\r\nb\rc\nd\xC3\xBF");
    select_text(&p, a, 0, 3); /* in place of it */
    ctrl(&p, win, 'V');
    CHECK(text_is(&p, a, "a\nb\nc\nd\xFF\t\xC5") && get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 8);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 8);
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && next_kind(&p) == 0);
    sx_win_key(w, win, 0, 'V' - '@', SX_WIN_MOD_CTRL | SX_WIN_MOD_ALT); /* AltGr: the program's */
    sx_win_key(w, win, 0, 'Z' - '@', SX_WIN_MOD_CTRL | SX_WIN_MOD_SHIFT);
    CHECK(next_kind(&p) == SX_WIN_EV_KEY && next_kind(&p) == SX_WIN_EV_KEY);
    CHECK(text_is(&p, a, "a\nb\nc\nd\xFF\t\xC5"));
    sx_win_destroy(w);
}

static void test_clip_refused(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    CHECK(replace(&p, a, 0, 0, "abc") == SX_WIN_OK);
    select_text(&p, a, 0, 3);
    ctrl(&p, win, 'V'); /* empty */
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_NO_TEXT, 0));
    (void)snprintf(b.text, sizeof b.text, "x\xE2\x82\xACy");
    ctrl(&p, win, 'V');
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_NOT_LATIN, 0x20AC));
    (void)snprintf(b.text, sizeof b.text, "x\x1By");
    ctrl(&p, win, 'V');
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_CONTROL, 033));
    (void)snprintf(b.text, sizeof b.text, "x\xC2\x85y"); /* 205 octal, not in ISO 8859-1's part */
    ctrl(&p, win, 'V');
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_CONTROL, 0x85));
    (void)snprintf(b.text, sizeof b.text, "x\xC5y"); /* not UTF-8 */
    ctrl(&p, win, 'V');
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_NOT_LATIN, 0xFFFD));
    CHECK(text_is(&p, a, "abc") && get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 3);
    b.refuses = true;
    ctrl(&p, win, 'X'); /* the host does not take it: nothing is cut */
    CHECK(refused(&p, a, SX_WIN_EDIT_CUT, SX_WIN_REASON_HOST, 0) && text_is(&p, a, "abc"));
    b.refuses = false;
    CHECK(set_prop(&p, a, SX_WIN_PROP_READ_ONLY, 1) == SX_WIN_OK);
    (void)snprintf(b.text, sizeof b.text, "zz");
    ctrl(&p, win, 'V');
    CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_READ_ONLY, 0));
    ctrl(&p, win, 'X');
    CHECK(refused(&p, a, SX_WIN_EDIT_CUT, SX_WIN_REASON_READ_ONLY, 0));
    CHECK(strcmp(b.text, "zz") == 0);
    ctrl(&p, win, 'Z');
    CHECK(refused(&p, a, SX_WIN_EDIT_UNDO, SX_WIN_REASON_READ_ONLY, 0));
    ctrl(&p, win, 'C');
    CHECK(strcmp(b.text, "abc") == 0 && text_is(&p, a, "abc") && next_kind(&p) == 0);
    sx_win_destroy(w);
}

static void test_clip_field(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t f = make(&p, SX_WIN_TEXT_FIELD, win, 0, 0, 100, 0, "NAME");
    CHECK(set_prop(&p, f, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    CHECK(get_prop(&p, f, SX_WIN_PROP_UNDO_STEPS) == 0); /* a new text has nothing to undo */
    ctrl(&p, win, 'A');
    ctrl(&p, win, 'X');
    CHECK(strcmp(b.text, "NAME") == 0 && text_is(&p, f, ""));
    ctrl(&p, win, 'V');
    ctrl(&p, win, 'V');
    CHECK(text_is(&p, f, "NAMENAME"));
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, f, "NAME"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && next_kind(&p) == 0);
    (void)snprintf(b.text, sizeof b.text, "x\r\n");
    ctrl(&p, win, 'V'); /* one line */
    CHECK(refused(&p, f, SX_WIN_EDIT_PASTE, SX_WIN_REASON_CONTROL, 012));
    (void)snprintf(b.text, sizeof b.text, "x\ty");
    ctrl(&p, win, 'V');
    CHECK(refused(&p, f, SX_WIN_EDIT_PASTE, SX_WIN_REASON_CONTROL, 011));
    memset(b.text, 'a', SX_WIN_TEXT_MAX - 3);
    b.text[SX_WIN_TEXT_MAX - 3] = '\0';
    ctrl(&p, win, 'V'); /* one over */
    CHECK(refused(&p, f, SX_WIN_EDIT_PASTE, SX_WIN_REASON_LIMIT, 0) && text_is(&p, f, "NAME"));
    b.text[SX_WIN_TEXT_MAX - 4] = '\0';
    ctrl(&p, win, 'V');
    CHECK(get_prop(&p, f, SX_WIN_PROP_TEXT_LENGTH) == SX_WIN_TEXT_MAX);
    CHECK(set_text(&p, f, "NEW") == SX_WIN_OK); /* 204 begins a new text */
    CHECK(get_prop(&p, f, SX_WIN_PROP_UNDO_STEPS) == 0);
    sx_win_destroy(w);
}

static void test_undo(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    ctrl(&p, win, 'Z'); /* nothing: taken, no event */
    CHECK(next_kind(&p) == 0);
    type(&p, win, "abc\rde");
    CHECK(get_prop(&p, a, SX_WIN_PROP_UNDO_STEPS) == 3); /* two runs and the line end */
    select_text(&p, a, 5, 1);
    type(&p, win, "X"); /* in place of the selection */
    CHECK(text_is(&p, a, "aXe"));
    type(&p, win, "Y"); /* the same run */
    sx_win_key(w, win, 0, 010, 0);
    CHECK(text_is(&p, a, "aXe"));
    while (next_kind(&p) != 0)
    {
    }
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, a, "aXYe") && next_kind(&p) == SX_WIN_EV_TEXT && ev_value(&p) == 4);
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, a, "abc\nde"));
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_START) == 5); /* selected as it was */
    CHECK(get_prop(&p, a, SX_WIN_PROP_SELECT_END) == 1);
    CHECK(replace(&p, a, 0, 1, "12") == SX_WIN_OK && text_is(&p, a, "12bc\nde"));
    CHECK(get_prop(&p, a, SX_WIN_PROP_UNDO_STEPS) == 4); /* 206 is a step */
    ctrl(&p, win, 'Z');
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, a, "abc\n"));
    ctrl(&p, win, 'Z');
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, a, "") && get_prop(&p, a, SX_WIN_PROP_UNDO_STEPS) == 0);
    CHECK(replace(&p, a, 0, 0, "text") == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_UNDO_STEPS, 1) == SX_WIN_BAD_ARGUMENT);
    CHECK(set_prop(&p, a, SX_WIN_PROP_UNDO_STEPS, 0) == SX_WIN_OK);
    ctrl(&p, win, 'Z');
    CHECK(text_is(&p, a, "text"));
    for (int i = 0; i < 130; i++)
    {
        CHECK(replace(&p, a, 0, 0, "x") == SX_WIN_OK);
    }
    CHECK(get_prop(&p, a, SX_WIN_PROP_UNDO_STEPS) == 100);
    for (int i = 0; i < 130; i++)
    {
        ctrl(&p, win, 'Z');
    }
    CHECK(get_prop(&p, a, SX_WIN_PROP_TEXT_LENGTH) == 34); /* the oldest 30 were dropped */
    sx_win_destroy(w);
}

/* The removed bytes kept are limited: a field's 4096. */
static void test_undo_limit(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t f = make(&p, SX_WIN_TEXT_FIELD, win, 0, 0, 100, 0, "");
    CHECK(set_prop(&p, f, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    char piece[SX_WIN_TEXT_MAX + 1];
    memset(piece, 'a', SX_WIN_TEXT_MAX);
    piece[SX_WIN_TEXT_MAX] = '\0';
    CHECK(replace(&p, f, 0, 0, piece) == SX_WIN_OK);
    CHECK(replace(&p, f, 0, 1, "") == SX_WIN_OK);
    CHECK(get_prop(&p, f, SX_WIN_PROP_UNDO_STEPS) == 2);
    CHECK(replace(&p, f, 0, SX_WIN_TEXT_MAX - 1, "b") == SX_WIN_OK); /* 4095 and 1: fits */
    CHECK(get_prop(&p, f, SX_WIN_PROP_UNDO_STEPS) == 3);
    CHECK(replace(&p, f, 0, 1, "c") == SX_WIN_OK); /* one over: the two oldest go */
    CHECK(get_prop(&p, f, SX_WIN_PROP_UNDO_STEPS) == 2);
    ctrl(&p, win, 'Z');
    ctrl(&p, win, 'Z');
    CHECK(get_prop(&p, f, SX_WIN_PROP_TEXT_LENGTH) == SX_WIN_TEXT_MAX - 1);
    ctrl(&p, win, 'Z');
    CHECK(get_prop(&p, f, SX_WIN_PROP_TEXT_LENGTH) == SX_WIN_TEXT_MAX - 1);
    sx_win_destroy(w);
}

/* A program's edits, carried out by the desktop in order. */
static void test_edit_call(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    const uint32_t l = make(&p, SX_WIN_LABEL, win, 0, 100, 0, 0, "L");
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) == 0);
    CHECK(replace(&p, a, 0, 0, "abc") == SX_WIN_OK);
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) == (1u << SX_WIN_EDIT_UNDO));
    select_text(&p, a, 1, 3);
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) == 016);
    CHECK(set_prop(&p, a, SX_WIN_PROP_EDITS, 0) == SX_WIN_BAD_ARGUMENT);
    sx_win_clipboard_has(w, true);
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) == 036);
    CHECK(set_prop(&p, a, SX_WIN_PROP_READ_ONLY, 1) == SX_WIN_OK);
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) == (1u << SX_WIN_EDIT_COPY));
    CHECK(set_prop(&p, a, SX_WIN_PROP_READ_ONLY, 0) == SX_WIN_OK);
    sx_win_clipboard_has(w, false);
    CHECK(edit_text(&p, a, 0) == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_EDIT_EDIT);
    CHECK(edit_text(&p, a, 5) == SX_WIN_BAD_ARGUMENT);
    CHECK(edit_text(&p, l, SX_WIN_EDIT_COPY) == SX_WIN_WRONG_KIND);
    CHECK(edit_text(&p, win, SX_WIN_EDIT_COPY) == SX_WIN_WRONG_KIND);
    CHECK(edit_text(&p, a + 1, SX_WIN_EDIT_COPY) != SX_WIN_OK);
    start(&p, SX_WIN_EDIT_TEXT, SX_WB_EDIT_SIZE);
    sx_win_put16(at(&p, SX_WB_EDIT_RESERVED), 1);
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_EDIT_RESERVED);
    CHECK(edit_text(&p, a, SX_WIN_EDIT_CUT) == SX_WIN_OK);
    CHECK(edit_text(&p, a, SX_WIN_EDIT_PASTE) == SX_WIN_OK);
    CHECK(edit_text(&p, a, SX_WIN_EDIT_PASTE) == SX_WIN_OK);
    CHECK(b.puts == 0 && b.gets == 0 && text_is(&p, a, "abc")); /* not by the program's thread */
    sx_win_run_edits(w);
    CHECK(b.puts == 1 && b.gets == 2 && text_is(&p, a, "abcbc"));
    CHECK(next_kind(&p) == SX_WIN_EV_TEXT && ev_value(&p) == 5 && next_kind(&p) == 0);
    CHECK(get_prop(&p, a, SX_WIN_PROP_EDITS) ==
          ((1u << SX_WIN_EDIT_UNDO) | (1u << SX_WIN_EDIT_PASTE))); /* it was put there from here */
    CHECK(edit_text(&p, a, SX_WIN_EDIT_UNDO) == SX_WIN_OK);
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    type(&p, win, "!"); /* the queued edit goes before the key */
    CHECK(text_is(&p, a, "abc!"));
    for (int i = 0; i < SX_WIN_EDITS_EACH; i++)
    {
        CHECK(edit_text(&p, a, SX_WIN_EDIT_COPY) == SX_WIN_OK);
    }
    CHECK(edit_text(&p, a, SX_WIN_EDIT_COPY) == SX_WIN_TOO_MANY && detail(&p) == 0);
    CHECK(close_win(&p, win) == SX_WIN_OK); /* its edits go with it */
    sx_win_run_edits(w);
    sx_win_destroy(w);
}

typedef struct
{
    Prog *p;
    uint32_t a;
    int how;
} Meanwhile;

/* What the program does while a cut's text is on its way to the host. */
static void change_meanwhile(void *arg)
{
    const Meanwhile *m = arg;
    if (m->how == 0)
    {
        CHECK(replace(m->p, m->a, 0, 0, "--") == SX_WIN_OK);
    }
    else
    {
        start(m->p, SX_WIN_DESTROY_ELEMENT, SX_WB_DESTROY_SIZE);
        sx_win_put32(at(m->p, SX_WB_DESTROY_HANDLE), m->a);
        CHECK(run(m->p) == SX_WIN_OK);
    }
}

static void test_clip_meanwhile(void)
{
    Prog p;
    Board b;
    SxWinService *w = edit_up(&p, &b);
    const uint32_t win = open_win(&p, "T");
    const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
    CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
    CHECK(replace(&p, a, 0, 0, "abc") == SX_WIN_OK);
    select_text(&p, a, 0, 2);
    Meanwhile m = {&p, a, 0};
    b.meanwhile = change_meanwhile;
    b.arg = &m;
    ctrl(&p, win, 'X');
    CHECK(refused(&p, a, SX_WIN_EDIT_CUT, SX_WIN_REASON_CHANGED, 0));
    CHECK(text_is(&p, a, "--abc"));
    m.how = 1;
    select_text(&p, a, 0, 2);
    ctrl(&p, win, 'X'); /* the element went: nothing more */
    CHECK(next_kind(&p) == 0 && b.puts == 2);
    sx_win_destroy(w);
}

/* SDL's own clipboard, with its dummy video driver, which keeps it inside SDL. */
static void test_clip_sdl(void)
{
    CHECK(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"));
    CHECK(SDL_InitSubSystem(SDL_INIT_VIDEO));
    const char *driver = SDL_GetCurrentVideoDriver();
    const bool inside = (driver != NULL && strcmp(driver, "dummy") == 0);
    CHECK(inside); /* never the host's clipboard */
    if (inside)
    {
        Prog p;
        Board b;
        SxWinService *w = edit_up(&p, &b);
        const SxWinClipboard c = sx_clip_sdl();
        sx_win_set_clipboard(w, &c);
        const uint32_t win = open_win(&p, "T");
        const uint32_t a = make(&p, SX_WIN_TEXT_AREA, win, 0, 0, 300, 100, "");
        CHECK(set_prop(&p, a, SX_WIN_PROP_KEYBOARD, 1) == SX_WIN_OK);
        ctrl(&p, win, 'V');
        CHECK(refused(&p, a, SX_WIN_EDIT_PASTE, SX_WIN_REASON_NO_TEXT, 0));
        CHECK(replace(&p, a, 0, 0, "a\n\xC6") == SX_WIN_OK);
        ctrl(&p, win, 'A');
        ctrl(&p, win, 'C');
        CHECK(SDL_HasClipboardText());
        char *got = SDL_GetClipboardText();
        CHECK(strcmp(got, "a\n\xC3\x86") == 0);
        SDL_free(got);
        CHECK(SDL_SetClipboardText("q\r\nr"));
        ctrl(&p, win, 'V');
        CHECK(text_is(&p, a, "q\nr"));
        sx_win_destroy(w);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    (void)SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}

const TestCase wincall_tests[] = {
    {"win_clip_area", test_clip_area},
    {"win_clip_refused", test_clip_refused},
    {"win_clip_field", test_clip_field},
    {"win_undo", test_undo},
    {"win_undo_limit", test_undo_limit},
    {"win_edit_call", test_edit_call},
    {"win_clip_meanwhile", test_clip_meanwhile},
    {"win_clip_sdl", test_clip_sdl},
    {"win_drawing_demo", test_drawing_demo},
    {"win_draw", test_draw},
    {"win_picture", test_picture},
    {"win_menu", test_menu},
    {"win_menu_rules", test_menu_rules},
    {"win_text_area", test_text_area},
    {"win_text_range", test_text_range},
    {"win_text_select", test_text_select},
    {"win_text_mouse", test_text_mouse},
    {"win_text_limit", test_text_limit},
    {"win_text_field", test_text_field},
    {"win_keyboard", test_keyboard},
    {"win_list", test_list},
    {"win_properties", test_properties},
    {"win_destroy_and_get_text", test_destroy_and_get_text},
    {"win_window_changes", test_window_changes},
    {"win_input", test_input},
    {"win_timers", test_timers},
    {"win_demo", test_demo},
    {"win_demo_stop", test_demo_stop},
    {"win_bytes", test_bytes},
    {"win_query_hello", test_query_hello},
    {"win_header", test_header},
    {"win_slice", test_slice},
    {"win_nested", test_nested},
    {"win_ownership", test_ownership},
    {"win_arguments", test_arguments},
    {"win_limits", test_limits},
    {"win_set_text", test_set_text},
    {"win_release_and_queue", test_release_and_queue},
    {"win_mask", test_mask},
    {"win_wait", test_wait},
    {NULL, NULL},
};
