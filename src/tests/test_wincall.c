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

#include "test.h"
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
    CHECK(sx_win_get32(at(&p, 20)) == 3); /* windows and elements */
    CHECK(sx_win_get16(at(&p, 24)) == 16 && sx_win_get16(at(&p, 26)) == 256);
    CHECK(sx_win_get16(at(&p, 28)) == 64 && sx_win_get16(at(&p, 30)) == 4096);
    CHECK(sx_win_get32(at(&p, 32)) == 0); /* no drawing batches */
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
    static const uint16_t UNBUILT[] = {2, 0102, 0177, 0201, 0301, 0400, 0500, 01400, 0xFFFF};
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
    sx_win_click(w, win, 200, 150);       /* not on the button */
    sx_win_click(w, win, 10 + 2, 60 + 3); /* on it */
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
    sx_win_click(w, win, 5 + 1, 5 + 1); /* where it would be without the containers */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    sx_win_click(w, win, 100 + 20 + 5 + 1, 50 + 10 + 5 + 4);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(sx_win_get32(event(&p) + SX_WE_ELEMENT) == button);
    CHECK(sx_win_get16(event(&p) + SX_WE_X) == 1 && sx_win_get16(event(&p) + SX_WE_Y) == 4);
    sx_win_click(w, win, 100 + 20 + 60, 50 + 10 + 5 + 4); /* right of the inner container */
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    /* An element made later lies on top. */
    CHECK(element(&p, SX_WIN_BUTTON, win, 120, 60, "Top of the rest") == SX_WIN_OK);
    const uint32_t top = made(&p);
    sx_win_click(w, win, 100 + 20 + 5 + 1, 50 + 10 + 5 + 4);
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
    fill_open(&p, 400, 200, 0x0010, "unknown flag");
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO && detail(&p) == SX_WB_OPEN_FLAGS);
    fill_open(&p, 400, 200, 0x0001, "resizable: not built");
    CHECK(run(&p) == SX_WIN_RESERVED_NOT_ZERO);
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
    CHECK(element(&p, 9, win, 0, 0, "x") == SX_WIN_BAD_ARGUMENT && detail(&p) == SX_WB_CREATE_KIND);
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
    sx_win_click(w, win, 150, 4);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_NO_EVENT);
    CHECK(set_text(&p, b, "A much longer text") == SX_WIN_OK);
    sx_win_click(w, win, 150, 4);
    CHECK(wait_event(&p, 0, 0) == SX_WIN_OK);
    CHECK(set_text(&p, b, "") == SX_WIN_OK);
    sx_win_click(w, win, 150, 4);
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
        sx_win_click(w, a, 2, 2);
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
    sx_win_click(w, a, 2, 2);
    sx_win_click(w, a, 3, 2);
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

/* The demo program, on its thread, as the desktop sees it: its window appears, two clicks on
 * "Click me" are counted, "Close" closes the window and ends the program. */
static void test_demo(void)
{
    SxWinService *w = sx_win_create();
    SxWinDemo *d = sx_windemo_start(w, 21);
    CHECK(d != NULL);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    WAIT_FOR(sx_win_next_new(w, &n));
    CHECK(n.handle != 0 && n.w == SX_WINDEMO_W && n.h == SX_WINDEMO_H);
    CHECK(n.flags == SX_WIN_FLAG_MINIMISE);
    WAIT_FOR(sx_win_count(w) == 4); /* the window, the label, two buttons */
    CHECK(sx_win_count(w) == 4);
    sx_win_set_shown(w, n.handle, 3);
    sx_win_click(w, n.handle, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2);
    sx_win_click(w, n.handle, SX_WINDEMO_CLICK_X + 2, SX_WINDEMO_CLICK_Y + 2);
    WAIT_FOR(sx_windemo_clicks(d) == 2);
    CHECK(sx_windemo_clicks(d) == 2);
    sx_win_click(w, n.handle, SX_WINDEMO_CLOSE_X + 2, SX_WINDEMO_CLOSE_Y + 2);
    WAIT_FOR(!sx_windemo_running(d));
    CHECK(!sx_windemo_running(d));
    CHECK(sx_win_next_gone(w) == 3);
    CHECK(sx_win_count(w) == 0);
    sx_windemo_stop(w, d);
    sx_win_destroy(w);
}

/* Stopping the demo while it waits (with no time limit) ends it and frees all it held. */
static void test_demo_stop(void)
{
    SxWinService *w = sx_win_create();
    SxWinDemo *d = sx_windemo_start(w, 22);
    WAIT_FOR(sx_win_count(w) == 4);
    const Uint64 t0 = SDL_GetTicks();
    sx_windemo_stop(w, d);
    CHECK(SDL_GetTicks() - t0 < 900); /* woken at once */
    CHECK(sx_win_count(w) == 0);
    CHECK(sx_win_add_program(w, 22) == SX_WIN_OK); /* its number is free again */
    sx_win_destroy(w);
}

const TestCase wincall_tests[] = {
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
