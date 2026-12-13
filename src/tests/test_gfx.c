/*
 * test_gfx.c - the graphics library (gfx/gfx.h): the same blocks, numbers and batches as
 * gfx/nd/GFXTEST.PLNC, against bytes written down from src/docs/window-call-design.md and
 * src/docs/graphics-library.md; the stored outputs of GFXTEST on the ND-100 and the ND-500
 * against the same bytes; and the library's own call, native and from both ND machines.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw, mkdtemp */

#include <ftw.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "gfx.h"
#include "kernel.h"
#include "proc.h"
#include "run.h"
#include "test.h"

#define WIN  0x01020003u /* a window's handle: kind 1, generation 2, slot 3 */
#define ELEM 0x02050004u
#define ADDR 0x1234u

/* What every build must print (GFXTEST's form): a name and a status, then words in hex. */
static const char EXPECTED[] =
    /* the blocks: design sections 4 (header), 6, 17 and 18 (fields), 5 (codes, octal there) */
    "QUERY 0\n"
    " 0000 0001 0000 0028 0000 0000 0000 0000\n"
    " 0000 0000 0000 0000 0000 0000 0000 0000\n"
    " 0000 0000 0000 0000\n"
    "HELLO 0\n"
    " 0001 0001 0000 0014 0000 0000 0000 0000\n"
    " 0001 0000\n"
    /* 100B = 40 hex, 36 bytes; 400 by 200, flags 5, -, address 1234 hex, 11 bytes, -, handle */
    "OPEN-WINDOW 0\n"
    " 0040 0001 0000 0024 0000 0000 0000 0000\n"
    " 0190 00C8 0005 0000 0000 1234 000B 0000\n"
    " 0000 0000\n"
    "CLOSE-WINDOW 0\n"
    " 0041 0001 0000 0014 0000 0000 0000 0000\n"
    " 0102 0003\n"
    "SET-TITLE 0\n"
    " 0042 0001 0000 001C 0000 0000 0000 0000\n"
    " 0102 0003 0000 1234 0007 0000\n"
    "MOVE-RESIZE 0\n"
    " 0043 0001 0000 001C 0000 0000 0000 0000\n"
    " 0102 0003 FFFB 003C 0140 00F0\n"
    "SHOW-HIDE 0\n"
    " 0044 0001 0000 0018 0000 0000 0000 0000\n"
    " 0102 0003 0001 0000\n"
    /* 200B = 80 hex, 44 bytes: kind, -, parent, x, y, width, height, text, -, handle */
    "CREATE-ELEMENT 0\n"
    " 0080 0001 0000 002C 0000 0000 0000 0000\n"
    " 0002 0000 0102 0003 000A 0014 0050 0018\n"
    " 0000 1234 0005 0000 0000 0000\n"
    "DESTROY-ELEMENT 0\n"
    " 0081 0001 0000 0014 0000 0000 0000 0000\n"
    " 0205 0004\n"
    "SET-PROPERTY 0\n"
    " 0082 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0009 0000 FFFF FFFF\n"
    "GET-PROPERTY 0\n"
    " 0083 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0005 0000 0000 0000\n"
    "SET-TEXT 0\n"
    " 0084 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0000 1234 000C 0000\n"
    "GET-TEXT 0\n"
    " 0085 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0000 1234 0050 0000\n"
    /* 100000 = 186A0 hex, 70000 = 11170 hex: high word first */
    "REPLACE-TEXT 0\n"
    " 0086 0001 0000 0024 0000 0000 0000 0000\n"
    " 0205 0004 0001 86A0 0001 86AA 0000 1234\n"
    " 0021 0000\n"
    "READ-TEXT 0\n"
    " 0087 0001 0000 0020 0000 0000 0000 0000\n"
    " 0205 0004 0001 1170 0000 1234 0040 0000\n"
    "INSERT-ROW 0\n"
    " 0088 0001 0000 0020 0000 0000 0000 0000\n"
    " 0205 0004 0000 0003 0000 1234 0006 0000\n"
    "REMOVE-ROWS 0\n"
    " 0089 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0000 0002 0000 0004\n"
    "EDIT-TEXT 0\n"
    " 008A 0001 0000 0018 0000 0000 0000 0000\n"
    " 0205 0004 0003 0000\n"
    "WAIT-EVENT 0\n"
    " 00C0 0001 0000 0038 0000 0000 0000 0000\n"
    " FFFF FFFF 0000 0006 0000 0000 0000 0000\n"
    " 0000 0000 0000 0000 0000 0000 0000 0000\n"
    " 0000 0000 0000 0000\n"
    "SET-TIMER 0\n"
    " 00C2 0001 0000 001C 0000 0000 0000 0000\n"
    " 0001 86A0 0001 0000 0000 0000\n"
    "CANCEL-TIMER 0\n"
    " 00C3 0001 0000 0014 0000 0000 0000 0000\n"
    " 0301 0007\n"
    "FLUSH-EVENTS 0\n"
    " 00C4 0001 0000 0014 0000 0000 0000 0000\n"
    " 0000 FFFE\n"
    /* 401B = 101 hex: the description's "SUBMIT-BATCH"; 65536 bytes */
    "SUBMIT-BATCH 0\n"
    " 0101 0001 0000 001C 0000 0000 0000 0000\n"
    " 0205 0004 0000 1234 0001 0000\n"
    "SMALL -103\n"
    /* times 16384 and 65536: 1638.4, 6553.6 */
    "0.1 16 0666\n"
    "0.1 32 0000 199A\n"
    "-0.1 16 F99A\n"
    "-0.1 32 FFFF E666\n"
    "1 16 4000\n"
    "1 32 0001 0000\n"
    "-2 16 8000\n"
    "-2 32 FFFE 0000\n"
    "2 -101\n"
    "2 32 0002 0000\n"
    "-2.5 -101\n"
    "-2.5 32 FFFD 8000\n"
    /* 0.5 up to 1, -0.5 up to 0, 1.5 up to 2, -1.5 up to -1 */
    "TIE+ 16 0001\n"
    "TIE+ 32 0000 0002\n"
    "TIE- 16 0000\n"
    "TIE- 32 FFFF FFFE\n"
    "TIE+3 16 0002\n"
    "TIE+3 32 0000 0006\n"
    "TIE-3 16 FFFF\n"
    "TIE-3 32 FFFF FFFA\n"
    /* 32767.5 rounds to 32768, too big; 32767.25 to 32767 */
    "TOP -101\n"
    "TOP 32 0001 FFFE\n"
    "BELOW-TOP 16 7FFF\n"
    "BELOW-TOP 32 0001 FFFD\n"
    /* 0.125 and 0.5; -0.375 and -1.5 */
    "TIE32 16 0000\n"
    "TIE32 32 0000 0001\n"
    "TIE32-3 16 0000\n"
    "TIE32-3 32 FFFF FFFF\n"
    "32767.5 -101\n"
    "32767.5 32 7FFF 8000\n"
    "-32768 -101\n"
    "-32768 32 8000 0000\n"
    "32768 -101\n"
    "32768 -101\n"
    "-32769 -101\n"
    "-32769 -101\n"
    "1E9 -101\n"
    "1E9 -101\n"
    /* form 1; stream header: version 1, space 2, form, 0. 0.9 = 399A hex */
    "BEGIN 0\n"
    "STREAM-1 0\n"
    " 0001 0002 0001 0000 0001 0008 0666 399A\n"
    " 0002 0008 E000 4000 0007 0008 0300 8010\n"
    " 0008 0008 0002 0000 0009 0008 0001 0000\n"
    "STREAM-2 0\n"
    " 0001 0002 0001 0000 0003 0014 0003 0000\n"
    " 0666 399A 1000 4000 E000 8000 0006 0014\n"
    " 1000 3000 0005 0000 4142 4344 4500 0000\n"
    " 000B 0004\n"
    "STREAM-3 0\n"
    " 0001 0002 0001 0000 0004 000C 0001 0000\n"
    " 0666 399A 0005 0010 0002 0000 0666 399A\n"
    " 1000 4000 000A 000C 0000 0000 4000 2000\n"
    " 0006 0010 0000 0000 0004 0000 4142 4344\n"
    /* form 2: 0.9 = 0.E666 hex */
    "BEGIN 0\n"
    "STREAM-1 0\n"
    " 0001 0002 0002 0000 0001 000C 0000 199A\n"
    " 0000 E666 0002 000C FFFF 8000 0001 0000\n"
    " 0007 0008 0300 8010 0008 0008 0002 0000\n"
    " 0009 0008 0001 0000\n"
    "STREAM-2 0\n"
    " 0001 0002 0002 0000 0003 0020 0003 0000\n"
    " 0000 199A 0000 E666 0000 4000 0001 0000\n"
    " FFFF 8000 FFFE 0000 0006 0018 0000 4000\n"
    " 0000 C000 0005 0000 4142 4344 4500 0000\n"
    " 000B 0004\n"
    "STREAM-3 0\n"
    " 0001 0002 0002 0000 0004 0010 0001 0000\n"
    " 0000 199A 0000 E666 0005 0018 0002 0000\n"
    " 0000 199A 0000 E666 0000 4000 0001 0000\n"
    " 000A 0014 0000 0000 0000 0000 0001 0000\n"
    " 0000 8000 0006 0014 0000 0000 0000 0000\n"
    " 0004 0000 4142 4344\n"
    /* refusals: design section 11 and the description's "Errors" */
    "NOT-OPEN -104\n"
    "NOT-OPEN -104\n"
    "SPACE -2\n"
    "FORM -2\n"
    "SMALL-BATCH -103\n"
    "EMPTY-SEND 0\n"
    "TOO-BIG -101\n"
    "FITS 0\n"
    "TOO-BIG -101\n"
    "NO-POINTS -2\n"
    "MANY-POINTS -2\n"
    "LONG-TEXT -2\n"
    /* the one record that was put; nothing of the refused ones */
    "KEPT 0\n"
    " 0001 0002 0001 0000 0003 0014 0003 0000\n"
    " 399A 0666 4000 1000 8000 E000\n"
    "TINY 0\n"
    "TOO-LONG -102\n"
    "TOO-LONG -102\n"
    "TOO-LONG -102\n"
    "CLEAR 0\n"
    "END\n";

/* ---- what this build prints ---- */

typedef struct
{
    char text[8192];
    size_t used;
} Output;

static Output s_out;
static uint8_t s_block[64];
static uint8_t s_memory[160];

static void out(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(s_out.text + s_out.used, sizeof s_out.text - s_out.used, format, args);
    va_end(args);
    CHECK(n >= 0 && s_out.used + (size_t)n < sizeof s_out.text);
    s_out.used += (n > 0) ? (size_t)n : 0;
}

static void status(const char *name, int st)
{
    out("%s %d\n", name, st);
}

static void words(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        out(" %04X", sx_win_get16(p + 2 * i));
        if (i % 8 == 7 || i + 1 == n)
        {
            out("\n");
        }
    }
}

/* A block; afterwards its bytes are all ones, so a byte the next fill leaves alone shows. */
static void show(const char *name, int st)
{
    status(name, st);
    words(s_block, sx_win_get32(s_block + SX_WB_SIZE) / 2);
    memset(s_block, 0xFF, sizeof s_block);
}

static void blocks_windows(SxGfxBlock b)
{
    show("QUERY", sx_gfx_query(b));
    show("HELLO", sx_gfx_hello(b, 1));
    show("OPEN-WINDOW", sx_gfx_open_window(b, 400, 200, 5, (SxGfxText){ADDR, 11}));
    show("CLOSE-WINDOW", sx_gfx_close_window(b, WIN));
    show("SET-TITLE", sx_gfx_set_title(b, WIN, (SxGfxText){ADDR, 7}));
    show("MOVE-RESIZE", sx_gfx_move_resize(b, WIN, -5, 60, 320, 240));
    show("SHOW-HIDE", sx_gfx_show_hide(b, WIN, 1));
    const SxGfxElement e = {2, WIN, 10, 20, 80, 24, {ADDR, 5}};
    show("CREATE-ELEMENT", sx_gfx_create_element(b, &e));
    show("DESTROY-ELEMENT", sx_gfx_destroy_element(b, ELEM));
    show("SET-PROPERTY", sx_gfx_set_property(b, ELEM, 9, 0xFFFFFFFFu));
    show("GET-PROPERTY", sx_gfx_get_property(b, ELEM, 5));
}

static void blocks_rest(SxGfxBlock b)
{
    show("SET-TEXT", sx_gfx_set_text(b, ELEM, (SxGfxText){ADDR, 12}));
    show("GET-TEXT", sx_gfx_get_text(b, ELEM, ADDR, 80));
    show("REPLACE-TEXT", sx_gfx_replace_text(b, ELEM, 100000, 100010, (SxGfxText){ADDR, 33}));
    show("READ-TEXT", sx_gfx_read_text(b, ELEM, 70000, ADDR, 64));
    show("INSERT-ROW", sx_gfx_insert_row(b, ELEM, 3, (SxGfxText){ADDR, 6}));
    show("REMOVE-ROWS", sx_gfx_remove_rows(b, ELEM, 2, 4));
    show("EDIT-TEXT", sx_gfx_edit_text(b, ELEM, 3));
    show("WAIT-EVENT", sx_gfx_wait_event(b, 0xFFFFFFFFu, 6));
    show("SET-TIMER", sx_gfx_set_timer(b, 100000, 1));
    show("CANCEL-TIMER", sx_gfx_cancel_timer(b, 0x03010007u));
    show("FLUSH-EVENTS", sx_gfx_flush_events(b, 0xFFFEu));
    show("SUBMIT-BATCH", sx_gfx_submit_batch(b, ELEM, ADDR, 65536));
    uint8_t small[18];
    status("SMALL", sx_gfx_close_window((SxGfxBlock){small, sizeof small}, WIN));
}

static void fixed(const char *name, double v)
{
    int16_t r16 = 0;
    int32_t r32 = 0;
    int st = sx_gfx_fix16(v, &r16);
    if (st == 0)
    {
        out("%s 16 %04X\n", name, (unsigned)(uint16_t)r16);
    }
    else
    {
        status(name, st);
    }
    st = sx_gfx_fix32(v, &r32);
    if (st == 0)
    {
        out("%s 32 %04X %04X\n", name, (unsigned)((uint32_t)r32 >> 16u),
            (unsigned)((uint32_t)r32 & 0xFFFFu));
    }
    else
    {
        status(name, st);
    }
}

static void numbers(void)
{
    const double half = 0.5 / 16384.0;
    const struct
    {
        const char *name;
        double v;
    } cases[] = {{"0.1", 0.1},
                 {"-0.1", -0.1},
                 {"1", 1.0},
                 {"-2", -2.0},
                 {"2", 2.0},
                 {"-2.5", -2.5},
                 {"TIE+", half},
                 {"TIE-", -half},
                 {"TIE+3", 3.0 * half},
                 {"TIE-3", -3.0 * half},
                 {"TOP", 2.0 - half},
                 {"BELOW-TOP", 2.0 - 1.5 * half},
                 {"TIE32", half / 4.0},
                 {"TIE32-3", -3.0 * half / 4.0},
                 {"32767.5", 32767.5},
                 {"-32768", -32768.0},
                 {"32768", 32768.0},
                 {"-32769", -32769.0},
                 {"1E9", 1.0E9}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        fixed(cases[i].name, cases[i].v);
    }
}

static const SxGfxPoint POINTS[] = {{0.1, 0.9}, {0.25, 1.0}, {-0.5, -2.0}};

static int begin(SxGfxBatch *b, int form)
{
    return sx_gfx_batch_begin(b, ELEM, SX_GFX_SPACE_NDC, form);
}

static void stream(const char *name, const SxGfxBatch *b, int st)
{
    status(name, st);
    words(b->bytes + SX_GFX_STREAM_AT, b->used / 2);
}

static void records(SxGfxBatch *b, int form)
{
    status("BEGIN", begin(b, form));
    (void)sx_gfx_move(b, 0.1, 0.9); /* the last status and the stream show a refusal */
    (void)sx_gfx_line(b, -0.5, 1.0);
    (void)sx_gfx_colour(b, 0x03008010u);
    (void)sx_gfx_line_style(b, 2);
    stream("STREAM-1", b, sx_gfx_fill_style(b, 1));
    (void)begin(b, form);
    (void)sx_gfx_polyline(b, 3, POINTS);
    (void)sx_gfx_text(b, (SxGfxPoint){0.25, 0.75}, (const uint8_t *)"ABCDE", 5);
    stream("STREAM-2", b, sx_gfx_clear(b));
    (void)begin(b, form);
    (void)sx_gfx_polymarker(b, 1, POINTS);
    (void)sx_gfx_fill_area(b, 2, POINTS);
    (void)sx_gfx_clip(b, (SxGfxPoint){0.0, 0.0}, (SxGfxPoint){1.0, 0.5});
    const int st = sx_gfx_text(b, (SxGfxPoint){0.0, 0.0}, (const uint8_t *)"ABCD", 4);
    stream("STREAM-3", b, st);
}

static void refusals(SxGfxBatch *b)
{
    const SxGfxPoint swapped[] = {{0.9, 0.1}, {1.0, 0.25}, {-2.0, -0.5}};
    const SxGfxPoint big[] = {{0.1, 0.9}, {0.25, 1.0}, {5.0, -2.0}};
    b->used = 0;
    status("NOT-OPEN", sx_gfx_move(b, 0.0, 0.0));
    status("NOT-OPEN", sx_gfx_batch_send(b));
    status("SPACE", sx_gfx_batch_begin(b, ELEM, 3, 1));
    status("FORM", sx_gfx_batch_begin(b, ELEM, 1, 0));
    SxGfxBatch small = {.bytes = s_memory, .room = 18};
    status("SMALL-BATCH", sx_gfx_batch_begin(&small, ELEM, 1, 1));
    (void)begin(b, 1);
    status("EMPTY-SEND", sx_gfx_batch_send(b));
    status("TOO-BIG", sx_gfx_move(b, 0.0, 2.0));
    status("FITS", sx_gfx_polyline(b, 3, swapped));
    status("TOO-BIG", sx_gfx_polyline(b, 3, big));
    status("NO-POINTS", sx_gfx_polyline(b, 0, POINTS));
    /* PLANC refuses more than its array holds; a C pointer has no bound, so a count over the
     * largest takes its place here. */
    status("MANY-POINTS", sx_gfx_polyline(b, 32768, POINTS));
    status("LONG-TEXT", sx_gfx_text(b, POINTS[0], (const uint8_t *)"ABCDE", 32768));
    stream("KEPT", b, 0);
    SxGfxBatch tiny = {.bytes = s_memory, .room = 44};
    status("TINY", begin(&tiny, 1));
    status("TOO-LONG", sx_gfx_move(&tiny, 0.0, 0.0));
    status("TOO-LONG", sx_gfx_polyline(&tiny, 1, POINTS));
    status("TOO-LONG", sx_gfx_text(&tiny, (SxGfxPoint){0.0, 0.0}, (const uint8_t *)"A", 1));
    status("CLEAR", sx_gfx_clear(&tiny));
}

/* Compare line by line, so a difference is named; a missing or extra line too. */
static void same_text(const char *who, const char *text)
{
    const char *want = EXPECTED;
    for (int line = 1; *want != '\0' || *text != '\0'; line++)
    {
        const size_t n = strcspn(want, "\n");
        const size_t m = strcspn(text, "\n");
        if (n != m || strncmp(want, text, n) != 0)
        {
            printf("%s line %d: want '%.*s' got '%.*s'\n", who, line, (int)n, want, (int)m, text);
            CHECK(false);
            return;
        }
        want += n + ((want[n] == '\n') ? 1u : 0u);
        text += m + ((text[m] == '\n') ? 1u : 0u);
    }
}

static void test_native_bytes(void)
{
    memset(&s_out, 0, sizeof s_out);
    memset(s_block, 0xFF, sizeof s_block);
    memset(s_memory, 0xFF, sizeof s_memory);
    const SxGfxBlock b = {s_block, sizeof s_block};
    blocks_windows(b);
    blocks_rest(b);
    numbers();
    SxGfxBatch batch = {.bytes = s_memory, .room = sizeof s_memory};
    records(&batch, SX_GFX_FORM_16);
    records(&batch, SX_GFX_FORM_32);
    refusals(&batch);
    out("END\n");
    same_text("native", s_out.text);
}

/* The path of a file of src/gfx/nd. */
static void nd_path(char *path, size_t size, const char *name)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    (void)snprintf(path, size, "%s/gfx/nd/%s", (src != NULL) ? src : ".", name);
}

static void stored_output(const char *name)
{
    static char text[8192];
    char path[600];
    nd_path(path, sizeof path, name);
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    const size_t n = (f != NULL) ? fread(text, 1, sizeof text - 1, f) : 0;
    CHECK(n > 0 && n < sizeof text - 1);
    text[n] = '\0';
    same_text(name, text);
    if (f != NULL)
    {
        (void)fclose(f);
    }
}

static void test_nd_bytes(void)
{
    stored_output("output-nd100.txt");
    stored_output("output-nd500.txt");
}

/* What only the native build can be given: values no 16-bit INTEGER and no ND float holds. */
static void test_native_only(void)
{
    const SxGfxBlock b = {s_block, sizeof s_block};
    CHECK(sx_gfx_move_resize(b, WIN, -32768, 65535, 1, 1) == 0);
    CHECK(sx_gfx_move_resize(b, WIN, 0, 65536, 1, 1) == SX_GFX_TOO_BIG);
    CHECK(sx_win_get16(s_block + SX_WB_VERSION) == 0);
    CHECK(sx_gfx_move_resize(b, WIN, 0, -32769, 1, 1) == SX_GFX_TOO_BIG);
    int32_t r = 77;
    int16_t r16 = 77;
    CHECK(sx_gfx_fix32((double)NAN, &r) == SX_GFX_TOO_BIG);
    CHECK(sx_gfx_fix32((double)INFINITY, &r) == SX_GFX_TOO_BIG);
    CHECK(sx_gfx_fix32(-(double)INFINITY, &r) == SX_GFX_TOO_BIG);
    CHECK(sx_gfx_fix16((double)NAN, &r16) == SX_GFX_TOO_BIG);
    CHECK(r == 77 && r16 == 77);
    /* 2^31 - 0.5, the last value under the limit, rounds over it */
    CHECK(sx_gfx_fix32(2147483647.5 / 65536.0, &r) == SX_GFX_TOO_BIG);
    CHECK(sx_gfx_fix32(2147483647.25 / 65536.0, &r) == 0 && r == INT32_MAX);
    CHECK(sx_gfx_fix32(-32768.0, &r) == 0 && r == INT32_MIN);
}

/* ---- the library's own call ---- */

typedef struct
{
    SxWinService *w;
    const SxWinMemory *mem;
    int calls;
} Caller;

static int make_call(void *context, uint32_t block)
{
    Caller *c = context;
    c->calls++;
    return sx_win_mon175(c->w, 7, c->mem, block);
}

/* What GFXSEND draws in its area at 10, 5 of its window (17 by 17 pixels), written by hand: the
 * line from 0,0 to 1,1; the area from 0.5,0 to 1,0.25; the marker at 0.25,0.75; '-' of SDL's font
 * (six pixels of its fourth row, two by two) at 0.5,0.75, cut off by the area. */
static const char *const PICTURE[17] = {
    "................#", ".#..#..#.......#.", "..#.#.#.......#..", "...###.......#...",
    ".#######....#....", "...###.....#.....", "..#.#.#...#......", ".#..#..#.#.......",
    "........#........", ".......#.........", "......#.#########", ".....#..#########",
    "....#...#########", "...#....#########", "..#.....#########", ".#......#########",
    "#.......#########"};

/* The window as the desktop draws it, against PICTURE. */
static void same_picture(const char *who, SxWinService *w, uint32_t window)
{
    SDL_Surface *on = SDL_CreateSurface(100, 100, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(on);
    CHECK(on != NULL && r != NULL);
    sx_win_draw(r, w, window, (SxRect){0, 0, 100, 100});
    (void)SDL_FlushRenderer(r);
    for (int y = 0; y < 17; y++)
    {
        for (int x = 0; x < 17; x++)
        {
            Uint8 red = 0;
            Uint8 green = 0;
            Uint8 blue = 0;
            CHECK(SDL_ReadSurfacePixel(on, 10 + x, 5 + y, &red, &green, &blue, NULL));
            const bool ink = (red == 16 && green == 128 && blue == 16);
            if (ink != (PICTURE[y][x] == '#'))
            {
                printf("%s: pixel %d,%d\n", who, x, y);
                CHECK(false);
            }
        }
    }
    sx_win_forget_renderer(w);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(on);
}

/* GFXSEND's calls, native: the batch fills twice and is sent by the library. */
static void test_native_send(void)
{
    static const SxGfxPoint fill[] = {{0.5, 0.0}, {1.0, 0.0}, {1.0, 0.25}, {0.5, 0.25}};
    static const SxGfxPoint mark[] = {{0.25, 0.75}};
    SxWinService *w = sx_win_create();
    CHECK(sx_win_add_program(w, 7) == SX_WIN_OK);
    static uint8_t memory[256];
    memset(memory, 0, sizeof memory);
    SxWinNativeMemory native = {.base = memory, .size = sizeof memory};
    const SxWinMemory mem = sx_win_native_memory(&native);
    Caller caller = {w, &mem, 0};
    const SxGfxBlock block = {memory, 64};
    CHECK(sx_gfx_open_window(block, 100, 100, 0, (SxGfxText){0, 0}) == 0);
    CHECK(make_call(&caller, 0) == SX_WIN_OK);
    const uint32_t window = sx_win_get32(memory + SX_WB_OPEN_HANDLE);
    const SxGfxElement e = {SX_WIN_DRAWING, window, 10, 5, 17, 17, {0, 0}};
    CHECK(sx_gfx_create_element(block, &e) == 0 && make_call(&caller, 0) == SX_WIN_OK);
    const uint32_t area = sx_win_get32(memory + SX_WB_CREATE_HANDLE);
    caller.calls = 0;
    SxGfxBatch b = {
        .call = make_call, .context = &caller, .bytes = memory + 64, .address = 64, .room = 72};
    CHECK(sx_gfx_batch_begin(&b, area, SX_GFX_SPACE_NDC, SX_GFX_FORM_16) == 0);
    CHECK(sx_gfx_colour(&b, 0x03108010u) == 0 && sx_gfx_move(&b, 0.0, 0.0) == 0);
    CHECK(sx_gfx_line(&b, 1.0, 1.0) == 0 && caller.calls == 0);
    CHECK(sx_gfx_fill_area(&b, 4, fill) == 0 && caller.calls == 1);
    CHECK(sx_gfx_polymarker(&b, 1, mark) == 0 && caller.calls == 2);
    CHECK(sx_gfx_text(&b, (SxGfxPoint){0.5, 0.75}, (const uint8_t *)"-", 1) == 0);
    CHECK(sx_gfx_batch_send(&b) == 0 && caller.calls == 3);
    same_picture("native", w, window);
    /* refused: the status is handed on, the batch and the record that caused it are told apart */
    CHECK(sx_gfx_batch_begin(&b, 1, SX_GFX_SPACE_NDC, SX_GFX_FORM_16) == 0);
    CHECK(sx_gfx_move(&b, 0.5, 0.25) == 0 && b.used == 16);
    CHECK(sx_gfx_batch_send(&b) == SX_WIN_NO_SUCH_HANDLE && b.used == 16);
    CHECK(sx_win_get16(memory + 64) == 0401 && sx_win_get32(memory + 80) == 1);
    CHECK(sx_win_get32(memory + 84) == 96 && sx_win_get32(memory + 88) == 16);
    sx_win_destroy(w);
}

/* The runs of GFXSEND.PROG and GFXSEND.DOM in sintranx (gfx_nd100_send, gfx_nd100_send_two,
 * gfx_nd500_send) are out of the build: the two programs were made with Norsk Data's compilers,
 * linkers and libraries and are not in the repository. They come back when nd-lang's tools can
 * build them (BUGS S55, S56, S57); gfx/nd/build.sh and the sources stay. */
#ifdef SX_GFX_ND_PROGRAMS
static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static int write_users(const char *dir)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    FILE *f = fopen(path, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n", f);
    return fclose(f);
}

typedef struct
{
    SxRunner *r;
    SxSession *s;
    const char *path;
    int rc;
    char why[512];
} NdRun;

static int SDLCALL nd_run(void *arg)
{
    NdRun *run = arg;
    run->rc = sx_run_program(run->r, run->s, run->path, "", run->why, sizeof run->why);
    return 0;
}

typedef struct
{
    SxConsole *c;
    NdRun run;
    SDL_Thread *thread;
    SxWinNew opened;
} NdSend;

/* What a GFXSEND printed: HELLO twice, OPEN-WINDOW, CREATE-ELEMENT; each record's status and the
 * words in the batch; the last send's status, its function code and its length; the refused send;
 * WAIT-EVENT. */
static void printed(const char *program, SxConsole *c)
{
    static const char *const LINES[] = {"0",    "-10",  "0",    "0",        "0 8",  "0 12", "0 16",
                                        "0 16", "0 10", "0 18", "0 257 36", "-3 8", "0"};
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    (void)sx_console_read_grid(c, grid, NULL, NULL);
    for (size_t i = 0; i < sizeof LINES / sizeof LINES[0]; i++)
    {
        const size_t n = strlen(LINES[i]);
        if (strncmp(grid[i], LINES[i], n) != 0 || (grid[i][n] != ' ' && grid[i][n] != 0))
        {
            printf("%s row %d: %.40s\n", program, (int)i, grid[i]);
            CHECK(false);
        }
    }
}

/* Each draws, then waits for the close box: all at once, then each one's picture and lines. */
static void pictures_of(const char *program, SxWinService *w, NdSend *send, int count)
{
    bool there = false;
    for (int i = 0; i < 2000 * count && !there; i++)
    {
        there = true;
        for (int n = 0; n < count; n++)
        {
            (void)(send[n].opened.handle != 0 || sx_win_next_new(w, &send[n].opened));
            there = there && send[n].opened.handle != 0 &&
                    sx_win_waiting(w, send[n].opened.owner);
        }
        SDL_Delay(5);
    }
    for (int n = 0; n < count; n++)
    {
        CHECK(send[n].opened.handle != 0 && sx_win_waiting(w, send[n].opened.owner));
        same_picture(program, w, send[n].opened.handle);
    }
    for (int n = 0; n < count; n++)
    {
        sx_win_close_box(w, send[n].opened.handle); /* not in the order of the threads */
    }
    for (int n = 0; n < count; n++)
    {
        if (!there)
        {
            sx_session_abort(send[n].run.s); /* it failed above: it must not hold up the test */
        }
        SDL_WaitThread(send[n].thread, NULL);
        if (send[n].run.rc != 0)
        {
            printf("%s: %s\n", program, send[n].run.why);
        }
        CHECK(send[n].run.rc == 0);
        printed(program, send[n].c);
    }
}

#define SEND_MAX 2

/* Run GFXSEND on its machine in sintranx, count of it at once. */
static void nd_send(const char *program, int count)
{
    char dir[] = "/tmp/sxgfxXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(NULL);
    SxProcTable *procs = sx_procs_create(w, tasks, NULL);
    sx_runner_set_procs(r, procs);
    nd_path(path, sizeof path, program);
    NdSend send[SEND_MAX];
    memset(send, 0, sizeof send);
    for (int n = 0; n < count; n++)
    {
        send[n].c = sx_console_create();
        send[n].run = (NdRun){.r = r, .path = path, .rc = -1};
        send[n].run.s = sx_session_create(r, send[n].c, "SYSTEM", 0);
    }
    for (int n = 0; n < count; n++)
    {
        send[n].thread = SDL_CreateThread(nd_run, "gfxsend", &send[n].run);
    }
    pictures_of(program, w, send, count);
    for (int n = 0; n < count; n++)
    {
        sx_session_destroy(r, send[n].run.s);
        sx_console_destroy(send[n].c);
    }
    sx_runner_destroy(r);
    sx_procs_destroy(procs);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)nftw(dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

static void test_nd100_send(void)
{
    nd_send("GFXSEND.PROG", 1);
}

static void test_nd100_send_two(void)
{
    nd_send("GFXSEND.PROG", 2);
}

static void test_nd500_send(void)
{
    nd_send("GFXSEND.DOM", 1);
}
#endif /* SX_GFX_ND_PROGRAMS */

const TestCase gfx_tests[] = {
    {"gfx_native_bytes", test_native_bytes},
    {"gfx_nd_bytes", test_nd_bytes},
    {"gfx_native_only", test_native_only},
    {"gfx_native_send", test_native_send},
#ifdef SX_GFX_ND_PROGRAMS
    {"gfx_nd100_send", test_nd100_send},
    {"gfx_nd100_send_two", test_nd100_send_two},
    {"gfx_nd500_send", test_nd500_send},
#endif
    {NULL, NULL},
};
