/*
 * test_console.c - the console grid and its key buffer (src/app/console.c).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "console.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "retroterm/rt_keymap.h"
#include "retroterm/rt_keys.h"
#include "retroterm/rt_render.h"

static char g_grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];

/* Row `row` of the grid with the trailing blanks cut off. */
static const char *row_text(SxConsole *c, int row, int *col, int *cur_row)
{
    static char line[SX_CONSOLE_COLS + 1];
    (void)sx_console_snapshot(c, g_grid, col, cur_row);
    memcpy(line, g_grid[row], SX_CONSOLE_COLS);
    int n = SX_CONSOLE_COLS;
    while (n > 0 && line[n - 1] == ' ')
    {
        n--;
    }
    line[n] = '\0';
    return line;
}

static void write_str(SxConsole *c, const char *s)
{
    sx_console_write(c, s, strlen(s));
}

static void test_console_cr_lf(void)
{
    SxConsole *c = sx_console_create();
    int col;
    int row;
    write_str(c, "@LIST-FILES\r\nABC");
    CHECK(strcmp(row_text(c, 0, &col, &row), "@LIST-FILES") == 0);
    CHECK(strcmp(row_text(c, 1, &col, &row), "ABC") == 0);
    CHECK(col == 3 && row == 1);
    sx_console_destroy(c);
}

static void test_console_lf_keeps_column(void)
{
    /* LF alone moves down and keeps the column, as on a terminal. */
    SxConsole *c = sx_console_create();
    int col;
    int row;
    write_str(c, "AB\nC");
    CHECK(strcmp(row_text(c, 1, &col, &row), "  C") == 0);
    sx_console_destroy(c);
}

static void test_console_text_lines(void)
{
    /* sintranx BUGS S46: a stop text from nd100x ("\n[STOP] ...\n[STOP] at P=...\n") ends its
     * lines with LF alone; on the terminal each line must start in column 0. */
    char out[128];
    CHECK(sx_text_lines("\n[STOP] A\n[STOP] B\n", out, sizeof out) == strlen("\r\n[STOP] A\r\n[STOP] B\r\n"));
    CHECK(strcmp(out, "\r\n[STOP] A\r\n[STOP] B\r\n") == 0);
    CHECK(sx_text_lines("X\r\nY", out, sizeof out) == 4 && strcmp(out, "X\r\nY") == 0); /* CR LF kept */
    CHECK(sx_text_lines("ABCDEF\n", out, 5) == 4 && strcmp(out, "ABCD") == 0);         /* cut, ended */
    SxConsole *c = sx_console_create();
    int col;
    int row;
    (void)sx_text_lines("\n[STOP] MON 214B: a long line\n[STOP] at P=000100\n", out, sizeof out);
    write_str(c, out);
    CHECK(strcmp(row_text(c, 1, &col, &row), "[STOP] MON 214B: a long line") == 0);
    CHECK(strcmp(row_text(c, 2, &col, &row), "[STOP] at P=000100") == 0);
    sx_console_destroy(c);
}

static void test_console_parity_and_control(void)
{
    SxConsole *c = sx_console_create();
    int col;
    int row;
    const char bytes[] = {(char)0301, 007, 'B', 010, 'X'}; /* A with parity, BEL, B, BS, X */
    sx_console_write(c, bytes, sizeof bytes);
    CHECK(strcmp(row_text(c, 0, &col, &row), "AX") == 0);
    CHECK(col == 2);
    sx_console_destroy(c);
}

static void test_console_scrolls(void)
{
    SxConsole *c = sx_console_create();
    int col;
    int row;
    char line[16];
    for (int i = 0; i < SX_CONSOLE_ROWS + 2; i++)
    {
        SDL_snprintf(line, sizeof line, "L%d\r\n", i);
        write_str(c, line);
    }
    /* ROWS + 2 lines and a final CR LF: the last line written is next to the bottom row,
     * and three lines have scrolled off the top. */
    char last[16];
    SDL_snprintf(last, sizeof last, "L%d", SX_CONSOLE_ROWS + 1);
    CHECK(strcmp(row_text(c, SX_CONSOLE_ROWS - 2, &col, &row), last) == 0);
    CHECK(strcmp(row_text(c, 0, &col, &row), "L3") == 0);
    CHECK(row == SX_CONSOLE_ROWS - 1 && col == 0);
    sx_console_destroy(c);
}

static void test_console_wraps_full_line(void)
{
    SxConsole *c = sx_console_create();
    int col;
    int row;
    char full[SX_CONSOLE_COLS + 1];
    memset(full, 'x', SX_CONSOLE_COLS);
    full[SX_CONSOLE_COLS] = '\0';
    write_str(c, full);
    (void)row_text(c, 0, &col, &row);
    CHECK(row == 0 && col == SX_CONSOLE_COLS - 1);
    /* A TDV 2200 stops at the last column (2215 4.2.7, EOL STOP, its default): the next
     * character overwrites it and the cursor stays (owner, 2026-12-03). */
    write_str(c, "y");
    CHECK(row_text(c, 0, &col, &row)[SX_CONSOLE_COLS - 1] == 'y');
    CHECK(row == 0 && col == SX_CONSOLE_COLS - 1);
    CHECK(strcmp(row_text(c, 1, &col, &row), "") == 0);
    CHECK(sx_console_column(c) == SX_CONSOLE_COLS - 1);
    sx_console_destroy(c);
}

/* Feed bytes to a terminal of the library itself, for comparing the console with it. */
static RtTerm *reference_term(RtModel model, const char *bytes, size_t len)
{
    RtTerm *t = rt_term_create(model, NULL, NULL);
    if (t != NULL)
    {
        rt_term_feed(t, (const uint8_t *)bytes, len);
    }
    return t;
}

/* Escape sequences are carried out (on at power-on): CSI row;col H places the cursor. The
 * grid is the same as the library's own terminal fed the same bytes. */
static void test_console_escape_sequences(void)
{
    SxConsole *c = sx_console_create();
    const char bytes[] = "AB\033[3;5HX";
    sx_console_write(c, bytes, sizeof bytes - 1);
    int col;
    int row;
    CHECK(strcmp(row_text(c, 2, &col, &row), "    X") == 0);
    CHECK(row == 2 && col == 5);
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, bytes, sizeof bytes - 1);
    CHECK(ref != NULL);
    for (int r = 0; ref != NULL && r < SX_CONSOLE_ROWS; r++)
    {
        const RtCell *cells = rt_term_row(ref, r);
        for (int k = 0; k < SX_CONSOLE_COLS; k++)
        {
            const uint32_t cp = cells[k].codepoint == 0 ? ' ' : cells[k].codepoint;
            CHECK(g_grid[r][k] == (char)cp);
        }
    }
    rt_term_destroy(ref);
    sx_console_destroy(c);
}

/* A question from the host (CSI 6 n, cursor position report) is answered into the keys, as
 * the terminal sends it; a console made without answers (an ssh line: the client is the
 * terminal) keeps quiet. */
static void test_console_answers(void)
{
    SxConsole *c = sx_console_create();
    write_str(c, "\033[6n");
    uint16_t keys[16];
    const size_t n = sx_console_peek_keys(c, keys, 16);
    CHECK(n >= 3 && keys[0] == 033 && keys[1] == '[');
    CHECK(n > 0 && keys[n - 1] == 'R');
    sx_console_destroy(c);
    SxConsole *q = sx_console_create_as(RT_MODEL_VT100, false);
    CHECK(q != NULL);
    write_str(q, "\033[6n");
    CHECK(sx_console_peek_keys(q, keys, 16) == 0);
    sx_console_destroy(q);
}

/* A VT100 console has 24 rows: the 25th row of the grid stays blank and the screen scrolls
 * at row 24. */
static void test_console_vt100_rows(void)
{
    SxConsole *c = sx_console_create_as(RT_MODEL_VT100, true);
    CHECK(sx_console_rows(c) == 24);
    CHECK(sx_console_model(c) == RT_MODEL_VT100);
    for (int i = 0; i < 30; i++)
    {
        write_str(c, "Z\r\n");
    }
    int col;
    int row;
    CHECK(strcmp(row_text(c, 24, &col, &row), "") == 0);
    CHECK(row == 23);
    sx_console_destroy(c);
    SxConsole *tdv = sx_console_create();
    CHECK(sx_console_rows(tdv) == 25);
    sx_console_destroy(tdv);
}

/* A window switched from TDV 2200 to VT100 and back (sx_console_set_model): the new terminal
 * starts blank, has the new model's rows, answers DSR as a VT100 and sends VT100 key bytes
 * (DEC VT100 User Guide EK-VT100-UG table 3-6: cursor keys ESC [ A, or ESC O A in application
 * cursor key mode set by ESC [ ? 1 h; PF1 ESC O P). */
static void test_console_set_model(void)
{
    SxConsole *c = sx_console_create();
    write_str(c, "TDV TEXT");
    CHECK(sx_console_set_model(c, RT_MODEL_VT100) == 0);
    CHECK(sx_console_model(c) == RT_MODEL_VT100);
    CHECK(sx_console_rows(c) == 24);
    int col;
    int row;
    CHECK(strcmp(row_text(c, 0, &col, &row), "") == 0);
    CHECK(col == 0 && row == 0);
    write_str(c, "\033[5;10H\033[6n");
    uint16_t keys[16];
    size_t n = sx_console_peek_keys(c, keys, 16);
    static const char dsr[] = "\033[5;10R";
    CHECK(n == strlen(dsr));
    for (size_t i = 0; i < n && i < strlen(dsr); i++)
    {
        CHECK(keys[i] == (uint8_t)dsr[i]);
    }
    while (sx_console_poll_key(c) >= 0)
    {
    }
    sx_console_set_bytes_only(c, true);
    CHECK(sx_console_host_key(c, RT_HOST_UP, 0, -1) == 0);
    n = sx_console_peek_keys(c, keys, 16);
    CHECK(n == 3 && keys[0] == 033 && keys[1] == '[' && keys[2] == 'A');
    while (sx_console_poll_key(c) >= 0)
    {
    }
    write_str(c, "\033[?1h");
    CHECK(sx_console_host_key(c, RT_HOST_UP, 0, -1) == 0);
    n = sx_console_peek_keys(c, keys, 16);
    CHECK(n == 3 && keys[0] == 033 && keys[1] == 'O' && keys[2] == 'A');
    while (sx_console_poll_key(c) >= 0)
    {
    }
    CHECK(sx_console_host_key(c, RT_HOST_F1, 0, -1) == 0);
    n = sx_console_peek_keys(c, keys, 16);
    CHECK(n == 3 && keys[0] == 033 && keys[1] == 'O' && keys[2] == 'P');
    while (sx_console_poll_key(c) >= 0)
    {
    }
    CHECK(sx_console_set_model(c, RT_MODEL_TDV2200) == 0);
    CHECK(sx_console_model(c) == RT_MODEL_TDV2200);
    CHECK(sx_console_rows(c) == 25);
    CHECK(sx_console_set_model(NULL, RT_MODEL_VT100) == -1);
    sx_console_destroy(c);
}

/* A key's bytes go in all together or not at all. */
static void test_console_put_bytes(void)
{
    SxConsole *c = sx_console_create();
    const uint8_t seq[] = {033, '[', 'A'};
    CHECK(sx_console_put_bytes(c, seq, sizeof seq) == 0);
    for (int i = 3; i < SX_CONSOLE_KEYS - 1; i++)
    {
        CHECK(sx_console_put_key(c, 'k') == 0);
    }
    CHECK(sx_console_put_bytes(c, seq, sizeof seq) == -1); /* 1 free, 3 needed */
    CHECK(sx_console_peek_keys(c, NULL, 0) == SX_CONSOLE_KEYS - 1);
    sx_console_destroy(c);
}

/* Keys of the host: at the shell the editing code, while a program runs the bytes the
 * TDV 2200 sends (rt_keys_tdv_host): ESCAPE is 033, F9 (HJELP) a sequence. */
static void test_console_host_keys(void)
{
    SxConsole *c = sx_console_create();
    CHECK(sx_console_host_key(c, RT_HOST_UP, 0, (int)SX_KEY_UP) == 0);
    uint16_t keys[16];
    CHECK(sx_console_peek_keys(c, keys, 16) == 1 && keys[0] == SX_KEY_UP);
    (void)sx_console_poll_key(c);
    sx_console_set_bytes_only(c, true);
    CHECK(sx_console_host_key(c, RT_HOST_ESCAPE, 0, 033) == 0);
    CHECK(sx_console_peek_keys(c, keys, 16) == 1 && keys[0] == 033);
    (void)sx_console_poll_key(c);
    CHECK(sx_console_host_key(c, RT_HOST_F1 + 8, 0, -1) == 0);
    uint8_t want[RT_KEYS_MAX];
    RtState st;
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, "", 0);
    rt_term_state(ref, &st);
    const RtKeyModes modes = rt_keys_modes(&st, RT_LANG_NORWEGIAN);
    const RtKeyPress p = rt_keys_tdv_host(RT_HOST_F1 + 8, 0, &modes, want, sizeof want);
    CHECK(p.bytes >= 1);
    const size_t n = sx_console_peek_keys(c, keys, 16);
    CHECK(p.bytes >= 1 && n == (size_t)p.bytes);
    for (size_t i = 0; p.bytes >= 1 && i < n && i < (size_t)p.bytes; i++)
    {
        CHECK(keys[i] == want[i]);
    }
    CHECK(sx_console_host_key(c, 'A', 0, -1) == 1); /* a letter: its text comes */
    rt_term_destroy(ref);
    sx_console_destroy(c);
}

/* Press a host key while a program runs and compare the bytes it reads. */
static bool program_reads(SxConsole *c, int host, int shell_key, const char *want, size_t len)
{
    uint16_t keys[16];
    const bool took = sx_console_host_key(c, host, 0, shell_key) == 0;
    const size_t n = sx_console_peek_keys(c, keys, 16);
    bool same = took && n == len;
    for (size_t i = 0; i < n && i < 16; i++)
    {
        same = same && i < len && keys[i] == (uint8_t)want[i];
        (void)sx_console_poll_key(c);
    }
    return same;
}
#define READS(host, shell, want) program_reads(c, host, (int)(shell), want, sizeof want - 1)

/* The arrows, Backspace and Delete: editing keys at the @ prompt, and while a program runs the
 * terminal's own bytes (TDV 2200: RetroTermWeb src/shared/spec/tdv2200/pc-keymap.json 1.1.0 and
 * keys.json; Backspace and the PC's Delete are both E14, DEL, 177). */
static void test_console_edit_keys_by_owner(void)
{
    SxConsole *c = sx_console_create();
    uint16_t keys[16];
    CHECK(sx_console_host_key(c, RT_HOST_BACKSPACE, 0, 010) == 0);
    CHECK(sx_console_host_key(c, RT_HOST_DELETE, 0, (int)SX_KEY_DELETE) == 0);
    CHECK(sx_console_peek_keys(c, keys, 16) == 2 && keys[0] == 010 && keys[1] == SX_KEY_DELETE);
    (void)sx_console_poll_key(c);
    (void)sx_console_poll_key(c);
    sx_console_set_bytes_only(c, true);
    CHECK(READS(RT_HOST_UP, SX_KEY_UP, "\034"));
    CHECK(READS(RT_HOST_DOWN, SX_KEY_DOWN, "\013"));
    CHECK(READS(RT_HOST_LEFT, SX_KEY_LEFT, "\010"));
    CHECK(READS(RT_HOST_RIGHT, SX_KEY_RIGHT, "\030"));
    CHECK(READS(RT_HOST_BACKSPACE, 010, "\177"));
    CHECK(READS(RT_HOST_DELETE, SX_KEY_DELETE, "\177"));
    sx_console_destroy(c);
    c = sx_console_create_as(RT_MODEL_VT100, true);
    sx_console_set_bytes_only(c, true);
    CHECK(READS(RT_HOST_UP, SX_KEY_UP, "\033[A"));
    CHECK(READS(RT_HOST_LEFT, SX_KEY_LEFT, "\033[D"));
    CHECK(READS(RT_HOST_BACKSPACE, 010, "\010"));
    sx_console_destroy(c);
}

/* A key put by its code (sx_console_put_key, the MCP tool terminal_send keys:["RIGHT"]) while a
 * program runs: the bytes the terminal sends for it, as the window's key of the same label gives
 * them; before, the codes above 0xFF were dropped and the caller was told "sent". */
static bool program_reads_put(SxConsole *c, uint16_t key, const char *want, size_t len)
{
    uint16_t keys[16];
    const bool took = sx_console_put_key(c, key) == 0;
    const size_t n = sx_console_peek_keys(c, keys, 16);
    bool same = took && n == len;
    for (size_t i = 0; i < n && i < 16; i++)
    {
        same = same && i < len && keys[i] == (uint8_t)want[i];
        (void)sx_console_poll_key(c);
    }
    return same;
}
#define PUT_READS(key, want) program_reads_put(c, key, want, sizeof want - 1)

static void test_console_put_key_while_program_runs(void)
{
    SxConsole *c = sx_console_create();
    sx_console_set_bytes_only(c, true);
    CHECK(PUT_READS(SX_KEY_UP, "\034"));
    CHECK(PUT_READS(SX_KEY_DOWN, "\013"));
    CHECK(PUT_READS(SX_KEY_LEFT, "\010"));
    CHECK(PUT_READS(SX_KEY_RIGHT, "\030"));
    CHECK(PUT_READS(SX_KEY_DELETE, "\177"));
    /* HOME and END: the bytes the window's Home and End keys give on this terminal */
    const uint16_t same_as_window[2] = {SX_KEY_HOME, SX_KEY_END};
    const int host[2] = {RT_HOST_HOME, RT_HOST_END};
    for (int i = 0; i < 2; i++)
    {
        uint16_t want[16];
        CHECK(sx_console_host_key(c, host[i], 0, -1) == 0);
        const size_t n = sx_console_peek_keys(c, want, 16);
        for (size_t j = 0; j < n; j++)
        {
            (void)sx_console_poll_key(c);
        }
        CHECK(n >= 1 && sx_console_put_key(c, same_as_window[i]) == 0);
        uint16_t got[16];
        CHECK(sx_console_peek_keys(c, got, 16) == n);
        for (size_t j = 0; j < n; j++)
        {
            CHECK(got[j] == want[j]);
            (void)sx_console_poll_key(c);
        }
    }
    sx_console_destroy(c);
    c = sx_console_create_as(RT_MODEL_VT100, true);
    sx_console_set_bytes_only(c, true);
    CHECK(PUT_READS(SX_KEY_UP, "\033[A"));
    CHECK(PUT_READS(SX_KEY_RIGHT, "\033[C"));
    CHECK(PUT_READS(SX_KEY_LEFT, "\033[D"));
    sx_console_destroy(c);
}

/* The on-screen keyboard's index of the TDV key with this name; -1 when none. */
static int vk_index_of(const char *name)
{
    const int key = rt_keys_find_name(name);
    for (int i = 0; key >= 0 && i < rt_vkeyboard_count(); i++)
    {
        RtVKey v;
        if (rt_vkeyboard_key(i, &v) == 1 && v.key == key)
        {
            return i;
        }
    }
    return -1;
}

/* A TDV key by its name (the MCP tool terminal_send): at the @ prompt the line editor gets its
 * own key for the cursor keys and the key's byte for a one-byte key; a key of several bytes
 * (MERK: ESC [ 0 0 _) gives the line editor nothing. While a program runs, the bytes the
 * TDV 2200 sends. */
static void test_console_tdv_key(void)
{
    SxConsole *c = sx_console_create();
    uint16_t keys[16];
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("UP"), 0) == 0);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("RETURN"), 0) == 0);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("DEL"), 0) == 0);
    CHECK(sx_console_peek_keys(c, keys, 16) == 3 && keys[2] == 0177); /* erases to the left */
    (void)sx_console_poll_key(c);
    (void)sx_console_poll_key(c);
    (void)sx_console_poll_key(c);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("UP"), 0) == 0);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("RETURN"), 0) == 0);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("MERK"), 0) == 1);
    CHECK(sx_console_peek_keys(c, keys, 16) == 2 && keys[0] == SX_KEY_UP && keys[1] == 015);
    (void)sx_console_poll_key(c);
    (void)sx_console_poll_key(c);
    sx_console_set_bytes_only(c, true);
    CHECK(sx_console_tdv_key(c, rt_keys_find_name("MERK"), 0) == 0);
    static const uint16_t MERK[5] = {033, '[', '0', '0', '_'};
    const size_t n = sx_console_peek_keys(c, keys, 16);
    CHECK(n == 5 && memcmp(keys, MERK, sizeof MERK) == 0);
    CHECK(sx_console_tdv_key(c, -2, 0) == -1);
    CHECK(sx_console_tdv_key(NULL, 0, 0) == -1);
    sx_console_destroy(c);
}

/* The on-screen keyboard at the @ prompt: the cursor keys reach the line editor as its own
 * keys (SX_KEY_), not as the TDV's escape sequences; RETURN as CR. */
static void test_console_vk_at_prompt(void)
{
    SxConsole *c = sx_console_create();
    RtVKeyboard kb;
    memset(&kb, 0, sizeof kb);
    const int up = vk_index_of("UP");
    const int left = vk_index_of("LEFT");
    const int ret = vk_index_of("RETURN");
    CHECK(up >= 0 && left >= 0 && ret >= 0);
    CHECK(sx_console_vk_press(c, &kb, up) == 0);
    CHECK(sx_console_vk_press(c, &kb, left) == 0);
    CHECK(sx_console_vk_press(c, &kb, ret) == 0);
    uint16_t keys[16];
    const size_t n = sx_console_peek_keys(c, keys, 16);
    CHECK(n == 3 && keys[0] == SX_KEY_UP && keys[1] == SX_KEY_LEFT && keys[2] == 015);
    sx_console_destroy(c);
}

/* The keyboard language: Norwegian until set (the system setting, main.c). */
static void test_console_language(void)
{
    SxConsole *c = sx_console_create();
    CHECK(sx_console_language(c) == RT_LANG_NORWEGIAN);
    sx_console_set_language(c, RT_LANG_GERMAN);
    CHECK(sx_console_language(c) == RT_LANG_GERMAN);
    sx_console_set_language(c, RT_LANG_COUNT); /* not a language: unchanged */
    CHECK(sx_console_language(c) == RT_LANG_GERMAN);
    CHECK(sx_console_language(NULL) == RT_LANG_NORWEGIAN);
    sx_console_destroy(c);
}

/* The window's picture: the console's copy drawn by rt_render is pixel for pixel the
 * library's own terminal, fed the same bytes, drawn the same way. */
static void test_console_pixels(void)
{
    SxConsole *c = sx_console_create();
    const char bytes[] = "@LIST-FILES\r\n\033[1mBOLD\033[0m \033[7mREV\033[0m\r\nend";
    sx_console_write(c, bytes, sizeof bytes - 1);
    static RtScreen mine;
    static RtScreen ref_screen;
    memset(&mine, 0, sizeof mine);
    memset(&ref_screen, 0, sizeof ref_screen);
    CHECK(sx_console_copy(c, &mine));
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, bytes, sizeof bytes - 1);
    CHECK(rt_term_copy(ref, &ref_screen));
    const RtLook look = rt_render_look(RT_MODEL_TDV2200);
    int w = 0;
    int h = 0;
    rt_render_size(&mine, &look, &w, &h);
    CHECK(w == 640 && h == 350);
    uint32_t *a = calloc((size_t)w * (size_t)h, sizeof *a);
    uint32_t *b = calloc((size_t)w * (size_t)h, sizeof *b);
    CHECK(a != NULL && b != NULL);
    if (a != NULL && b != NULL)
    {
        RtSurface sa = {a, w, h, (size_t)w * 4u, RT_PIXEL_ARGB32};
        RtSurface sb = {b, w, h, (size_t)w * 4u, RT_PIXEL_ARGB32};
        static RtPainter pa;
        static RtPainter pb;
        memset(&pa, 0, sizeof pa);
        memset(&pb, 0, sizeof pb);
        CHECK(rt_render_paint(&pa, &mine, &look, &sa, NULL) > 0);
        CHECK(rt_render_paint(&pb, &ref_screen, &look, &sb, NULL) > 0);
        CHECK(memcmp(a, b, (size_t)w * (size_t)h * sizeof *a) == 0);
        size_t lit = 0; /* the text is drawn: not every pixel is the background */
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        {
            lit += (a[i] != a[0]) ? 1u : 0u;
        }
        CHECK(lit > 100);
    }
    free(a);
    free(b);
    rt_term_destroy(ref);
    sx_console_destroy(c);
}

static void test_console_keys_in_order(void)
{
    SxConsole *c = sx_console_create();
    CHECK(sx_console_poll_key(c) == -1);
    CHECK(sx_console_put_key(c, 'A') == 0);
    CHECK(sx_console_put_key(c, 015) == 0);
    CHECK(sx_console_read_key(c) == 'A');
    CHECK(sx_console_poll_key(c) == 015);
    CHECK(sx_console_poll_key(c) == -1);
    sx_console_destroy(c);
}

static void test_console_full_buffer_loses_key(void)
{
    SxConsole *c = sx_console_create();
    for (int i = 0; i < SX_CONSOLE_KEYS; i++)
    {
        CHECK(sx_console_put_key(c, (uint8_t)'a') == 0);
    }
    CHECK(sx_console_put_key(c, (uint8_t)'b') == -1);
    sx_console_destroy(c);
}

static int SDLCALL reader(void *arg)
{
    return sx_console_read_key((SxConsole *)arg);
}

static void test_console_read_waits_for_key(void)
{
    SxConsole *c = sx_console_create();
    SDL_Thread *t = SDL_CreateThread(reader, "reader", c);
    CHECK(t != NULL);
    CHECK(sx_console_put_key(c, 'Q') == 0);
    int got = 0;
    SDL_WaitThread(t, &got);
    CHECK(got == 'Q');
    sx_console_destroy(c);
}

/* A program waits for a key only while a reader is blocked in the console for want of one
 * (sx_console_reader_waiting): not before the read, yes during it, not after the key came. A
 * watcher (the round runner) types its next line on this state, not on a timer. */
static int SDLCALL program_reader(void *arg)
{
    return sx_console_wait_keys((SxConsole *)arg, 0); /* as a program reads (run/run.c) */
}

static void test_console_reader_waiting(void)
{
    SxConsole *c = sx_console_create();
    CHECK(!sx_console_reader_waiting(c));
    SDL_Thread *t = SDL_CreateThread(program_reader, "reader", c);
    CHECK(t != NULL);
    bool waiting = false;
    for (int i = 0; i < 1000 && !waiting; i++)
    {
        SDL_Delay(2);
        waiting = sx_console_reader_waiting(c);
    }
    CHECK(waiting);
    CHECK(sx_console_put_key(c, 'Q') == 0);
    int got = 0;
    SDL_WaitThread(t, &got);
    CHECK(got == 1);                      /* a key is there; the reader takes it next */
    CHECK(!sx_console_reader_waiting(c)); /* not waiting: no reader, and a key waits */
    CHECK(!sx_console_reader_waiting(NULL));
    sx_console_destroy(c);
}

static void test_console_close_wakes_reader(void)
{
    SxConsole *c = sx_console_create();
    SDL_Thread *t = SDL_CreateThread(reader, "reader", c);
    CHECK(t != NULL);
    sx_console_close(c);
    int got = 0;
    SDL_WaitThread(t, &got);
    CHECK(got == -1);
    CHECK(sx_console_put_key(c, 'Z') == -1); /* nothing goes in after close */
    sx_console_destroy(c);
}

/* A reader outside the window: its copy leaves the window's "changed" flag alone, and the
 * change count moves with every write. */
static void test_console_read_grid_keeps_changed(void)
{
    SxConsole *c = sx_console_create();
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    int col = -1;
    int row = -1;
    const uint64_t g0 = sx_console_read_grid(c, grid, &col, &row);
    CHECK(sx_console_write(c, "AB", 2) == 0);
    const uint64_t g1 = sx_console_read_grid(c, grid, &col, &row);
    CHECK(g1 != g0);
    CHECK(grid[0][0] == 'A' && grid[0][1] == 'B' && col == 2 && row == 0);
    CHECK(sx_console_snapshot(c, grid, &col, &row)); /* the window still sees the change */
    CHECK(sx_console_read_grid(c, grid, NULL, NULL) == g1); /* drawing does not count */
    CHECK(sx_console_read_grid(NULL, grid, NULL, NULL) == 0);
    sx_console_destroy(c);
}

static int SDLCALL writer(void *arg)
{
    SxConsole *c = arg;
    return sx_console_write(c, "X", 1);
}

/* The wait returns at once for a change already made, on a write from another thread, after
 * the time when nothing changes, and with -1 when the window closes. */
static void test_console_wait_change(void)
{
    SxConsole *c = sx_console_create();
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    const uint64_t g0 = sx_console_read_grid(c, grid, NULL, NULL);
    CHECK(sx_console_write(c, "a", 1) == 0);
    CHECK(sx_console_wait_change(c, g0, 0) == 0); /* already changed */
    const uint64_t g1 = sx_console_read_grid(c, grid, NULL, NULL);
    CHECK(sx_console_wait_change(c, g1, 20) == 1); /* nothing changes: time runs out */
    SDL_Thread *t = SDL_CreateThread(writer, "writer", c);
    CHECK(t != NULL);
    CHECK(sx_console_wait_change(c, g1, 10000) == 0);
    SDL_WaitThread(t, NULL);
    const uint64_t g2 = sx_console_read_grid(c, grid, NULL, NULL);
    sx_console_close(c);
    CHECK(sx_console_wait_change(c, g2, 10000) == -1);
    CHECK(sx_console_wait_change(NULL, 0, 0) == -1);
    sx_console_destroy(c);
}

/* The bytes ALT and a host key send while a program runs, read from the key ring. */
static size_t alt_bytes(SxConsole *c, int host, uint16_t *keys, size_t cap)
{
    while (sx_console_poll_key(c) >= 0)
    {
    }
    (void)sx_console_host_key(c, host, RT_MOD_ALT, -1);
    return sx_console_peek_keys(c, keys, cap);
}

/* The bytes of a TDV key as ALT sends it (Extended Control Mode, rt_keys_tdv_code). */
static int tdv_code_bytes(int key, uint8_t *out, size_t cap)
{
    RtState st;
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, "", 0);
    rt_term_state(ref, &st);
    RtKeyModes modes = rt_keys_modes(&st, RT_LANG_NORWEGIAN);
    modes.extended = true;
    modes.app_keypad = false;
    const int n = rt_keys_tdv_code(key, RT_MOD_ALT, &modes, out, cap);
    rt_term_destroy(ref);
    return n;
}

/* The user's ALT keys (sx_console_set_keymap): a changed slot sends its TDV key, a slot set to
 * none sends nothing, the others the library's key; NULL is the library's table again. */
static void test_console_keymap(void)
{
    SxConsole *c = sx_console_create();
    sx_console_set_bytes_only(c, true);
    uint16_t keys[16];
    uint8_t want[RT_KEYS_MAX];
    const int hjelp = rt_keys_find_name("HJELP");
    const int slutt = rt_keys_find_name("SLUTT");
    CHECK(hjelp >= 0 && slutt >= 0 && rt_keymap_alt(NULL, 'H', false) == hjelp);
    int n = tdv_code_bytes(hjelp, want, sizeof want);
    size_t got = alt_bytes(c, 'H', keys, 16);
    CHECK(n > 0 && got == (size_t)n);
    RtKeymap map;
    rt_keymap_defaults(&map);
    map.key[0] = slutt;          /* slot 0 is Alt+H (rt_keymap_slots) */
    map.key[1] = RT_KEYMAP_NONE; /* slot 1 is Alt+S */
    CHECK(rt_keymap_slots(NULL)[0].host == 'H' && rt_keymap_slots(NULL)[1].host == 'S');
    sx_console_set_keymap(c, &map);
    n = tdv_code_bytes(slutt, want, sizeof want);
    got = alt_bytes(c, 'H', keys, 16);
    CHECK(n > 0 && got == (size_t)n);
    for (size_t i = 0; n > 0 && i < got && i < (size_t)n; i++)
    {
        CHECK(keys[i] == want[i]);
    }
    CHECK(alt_bytes(c, 'S', keys, 16) == 0);
    sx_console_set_keymap(c, NULL);
    n = tdv_code_bytes(rt_keymap_alt(NULL, 'S', false), want, sizeof want);
    CHECK(n > 0 && alt_bytes(c, 'S', keys, 16) == (size_t)n);
    sx_console_destroy(c);
}

/* The bytes a host key alone (or with SHIFT) sends while a program runs. */
static size_t plain_bytes(SxConsole *c, int host, unsigned mods, uint16_t *keys, size_t cap)
{
    while (sx_console_poll_key(c) >= 0)
    {
    }
    (void)sx_console_host_key(c, host, mods, -1);
    return sx_console_peek_keys(c, keys, cap);
}

/* The bytes of a TDV key pressed alone in the console's modes (rt_keys_tdv_press). */
static int tdv_press_bytes(int key, uint8_t *out, size_t cap)
{
    RtState st;
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, "", 0);
    rt_term_state(ref, &st);
    const RtKeyModes modes = rt_keys_modes(&st, RT_LANG_NORWEGIAN);
    const int n = rt_keys_tdv_press(key, 0u, &modes, out, cap);
    rt_term_destroy(ref);
    return n;
}

/* The plain slots of the user's map (rt_keymap_plain): Home set to SLUTT sends SLUTT's bytes,
 * Shift+F9 set to none sends nothing, an unchanged Home sends what the library gives it. */
static void test_console_plain_keymap(void)
{
    SxConsole *c = sx_console_create();
    sx_console_set_bytes_only(c, true);
    uint16_t keys[16];
    uint8_t want[RT_KEYS_MAX];
    uint8_t lib[RT_KEYS_MAX];
    RtState st;
    RtTerm *ref = reference_term(RT_MODEL_TDV2200, "", 0);
    rt_term_state(ref, &st);
    const RtKeyModes modes = rt_keys_modes(&st, RT_LANG_NORWEGIAN);
    const RtKeyPress home = rt_keys_tdv_host(RT_HOST_HOME, 0u, &modes, lib, sizeof lib);
    const RtKeyPress f9 = rt_keys_tdv_host(RT_HOST_F1 + 8, RT_MOD_SHIFT, &modes, want, sizeof want);
    rt_term_destroy(ref);
    CHECK(home.bytes > 0 && plain_bytes(c, RT_HOST_HOME, 0u, keys, 16) == (size_t)home.bytes);
    CHECK(f9.bytes > 0 && plain_bytes(c, RT_HOST_F1 + 8, RT_MOD_SHIFT, keys, 16) == (size_t)f9.bytes);
    RtKeymap map;
    rt_keymap_defaults(&map);
    const int slutt = rt_keys_find_name("SLUTT");
    CHECK(rt_keymap_take(&map, "key.Home", "SLUTT") == 0);
    CHECK(rt_keymap_take(&map, "key.Shift+F9", "none") == 0);
    sx_console_set_keymap(c, &map);
    const int n = tdv_press_bytes(slutt, want, sizeof want);
    const size_t got = plain_bytes(c, RT_HOST_HOME, 0u, keys, 16);
    CHECK(n > 0 && got == (size_t)n);
    for (size_t i = 0; n > 0 && i < got && i < (size_t)n; i++)
    {
        CHECK(keys[i] == want[i]);
    }
    CHECK(plain_bytes(c, RT_HOST_F1 + 8, RT_MOD_SHIFT, keys, 16) == 0);
    sx_console_set_keymap(c, NULL);
    CHECK(plain_bytes(c, RT_HOST_HOME, 0u, keys, 16) == (size_t)home.bytes);
    sx_console_destroy(c);
}

/* A drag marks text (sx_console_select_start / _to); its text is UTF-8 by rt_screen_text, rows
 * joined by LF, the blanks at the end left out; a click without a drag marks nothing. */
static void test_console_selection(void)
{
    SxConsole *c = sx_console_create();
    static const char TEXT[] = "HELLO WORLD\r\nSECOND LINE\r\n";
    (void)sx_console_write(c, TEXT, strlen(TEXT));
    RtSelection sel;
    char out[256];
    sx_console_selection(c, &sel);
    CHECK(!sel.on && sx_console_selection_text(c, out, sizeof out) == 0 && out[0] == '\0');
    sx_console_select_start(c, 0, 6);
    sx_console_selection(c, &sel);
    CHECK(!sel.on); /* a press alone marks nothing */
    sx_console_select_to(c, 0, 10);
    sx_console_selection(c, &sel);
    CHECK(sel.on && sel.row0 == 0 && sel.col0 == 6 && sel.row1 == 0 && sel.col1 == 10);
    CHECK(sx_console_selection_text(c, out, sizeof out) == 5 && strcmp(out, "WORLD") == 0);
    sx_console_select_to(c, 1, 5);
    CHECK(sx_console_selection_text(c, out, sizeof out) > 0 && strcmp(out, "WORLD\nSECOND") == 0);
    sx_console_select_clear(c);
    sx_console_selection(c, &sel);
    CHECK(!sel.on && sx_console_selection_text(c, out, sizeof out) == 0);
    sx_console_selection(NULL, &sel);
    CHECK(!sel.on);
    sx_console_destroy(c);
}

/* Paste goes in as typed keys (rt_keys_text): at the prompt each byte, the Norwegian AE OE AA
 * as their 7-bit codes [ \ ]; every line end (LF, CR LF or CR) as one CR, the byte RETURN
 * sends, because the @ prompt ignores LF (measured 2026-12-04: two lines pasted with LF glued
 * into one word); while a program runs, the same bytes. */
static void test_console_paste(void)
{
    SxConsole *c = sx_console_create();
    uint16_t keys[32];
    static const char TEXT[] = "A\xc3\x86\xc3\x98\xc3\x85" "b\nc\r\nd\re";
    CHECK(sx_console_paste(c, TEXT, strlen(TEXT)) == 11);
    static const uint16_t WANT[11] = {'A', '[', '\\', ']', 'b', '\r', 'c', '\r', 'd', '\r', 'e'};
    CHECK(sx_console_peek_keys(c, keys, 32) == 11 && memcmp(keys, WANT, sizeof WANT) == 0);
    while (sx_console_poll_key(c) >= 0)
    {
    }
    sx_console_set_bytes_only(c, true);
    CHECK(sx_console_paste(c, "xy", 2) == 2);
    CHECK(sx_console_peek_keys(c, keys, 32) == 2 && keys[0] == 'x' && keys[1] == 'y');
    CHECK(sx_console_paste(NULL, "x", 1) == 0 && sx_console_paste(c, NULL, 1) == 0);
    sx_console_destroy(c);
}

/* A paste longer than the key ring (SX_CONSOLE_KEYS) is not cut off: what does not fit waits
 * and goes into the ring as the program reads, in order, every byte; a Norwegian letter at
 * the far end still comes as its 7-bit code. */
static void test_console_paste_long(void)
{
    SxConsole *c = sx_console_create();
    enum { N = 3 * SX_CONSOLE_KEYS + 7 };
    static char text[N + 3];
    for (int i = 0; i < N; i++)
    {
        text[i] = (char)('a' + (i % 26));
    }
    text[N] = '\xc3'; /* AE, U+00C6 */
    text[N + 1] = '\x86';
    text[N + 2] = 0;
    CHECK(sx_console_paste(c, text, (size_t)N + 2u) == (size_t)N + 1u);
    CHECK(sx_console_peek_keys(c, NULL, 0) == SX_CONSOLE_KEYS);
    int got = 0;
    int in_order = 1;
    int key;
    while ((key = sx_console_poll_key(c)) >= 0)
    {
        const int want = (got < N) ? ('a' + (got % 26)) : '[';
        if (key != want)
        {
            in_order = 0;
        }
        got++;
    }
    CHECK(got == N + 1 && in_order == 1);
    /* the blocking read takes the rest the same way */
    CHECK(sx_console_paste(c, text, (size_t)SX_CONSOLE_KEYS + 5u) == (size_t)SX_CONSOLE_KEYS + 5u);
    got = 0;
    while (got < SX_CONSOLE_KEYS + 5 && sx_console_read_key(c) == 'a' + (got % 26))
    {
        got++;
    }
    CHECK(got == SX_CONSOLE_KEYS + 5 && sx_console_peek_keys(c, NULL, 0) == 0);
    sx_console_destroy(c);
}

/* Every byte written is kept, as written (parity bit and control codes too), in the order
 * written, so a reader can take the bytes since a count it saw before
 * (sx_console_output_since). The oldest go when more than SX_CONSOLE_OUTPUT_KEEP are kept. */
static void test_console_output_log(void)
{
    SxConsole *c = sx_console_create();
    char out[64];
    uint64_t total = 99;
    CHECK(sx_console_output_since(c, 0, out, sizeof out, &total) == 0 && total == 0);
    const char first[] = {'A', '\r', '\n', (char)0xC0, 033, '[', 'K'};
    CHECK(sx_console_write(c, first, sizeof first) == 0);
    CHECK(sx_console_output_since(c, 0, out, sizeof out, &total) == sizeof first);
    CHECK(total == sizeof first && memcmp(out, first, sizeof first) == 0);
    write_str(c, "@");
    CHECK(sx_console_output_since(c, total, out, sizeof out, &total) == 1 && out[0] == '@');
    CHECK(total == sizeof first + 1);
    /* Only cap bytes are given, the first ones after from. */
    CHECK(sx_console_output_since(c, 0, out, 2, &total) == 2 && out[0] == 'A' && out[1] == '\r');
    /* A count from the future gives nothing. */
    CHECK(sx_console_output_since(c, total + 5, out, sizeof out, &total) == 0);
    sx_console_destroy(c);

    /* More than the log keeps: a count that is gone starts at the oldest byte kept. */
    c = sx_console_create();
    static char big[SX_CONSOLE_OUTPUT_KEEP + 10];
    memset(big, 'x', sizeof big);
    big[10] = 'y';
    CHECK(sx_console_write(c, big, sizeof big) == 0);
    CHECK(sx_console_output_since(c, 0, out, 1, &total) == 1 && out[0] == 'y');
    CHECK(total == sizeof big);
    CHECK(sx_console_output_since(NULL, 0, out, 1, &total) == 0);
    sx_console_destroy(c);
}


/* Row `row` of a copied screen as text, trailing blanks cut. */
static const char *screen_row(const RtScreen *s, int row)
{
    static char line[SX_CONSOLE_COLS + 1];
    int n = 0;
    for (int k = 0; k < SX_CONSOLE_COLS; k++)
    {
        const uint32_t code = s->cells[row][k].codepoint;
        line[k] = (code >= 0x20u && code < 0x7Fu) ? (char)code : ' ';
        if (line[k] != ' ')
        {
            n = k + 1;
        }
    }
    line[n] = '\0';
    return line;
}

/* Lines written past the bottom are kept: the window can scroll back to them and forward again
 * while the screen itself stays 80 x 25. */
static void test_console_scrollback(void)
{
    SxConsole *c = sx_console_create();
    static RtScreen screen; /* large: not on the stack */
    char line[16];
    CHECK(sx_console_history_lines(c) == 0);
    CHECK(sx_console_scroll_view(c, 5) == 0); /* nothing kept: nowhere to go */
    for (int i = 0; i < 40; i++)
    {
        snprintf(line, sizeof line, "L%02d\r\n", i);
        write_str(c, line);
    }
    /* 40 lines and the empty line of the cursor: 41 rows, 25 on the screen, 16 rolled off. */
    CHECK(sx_console_history_lines(c) == 16);
    memset(&screen, 0, sizeof screen);
    (void)sx_console_copy(c, &screen);
    CHECK(strcmp(screen_row(&screen, 0), "L16") == 0);
    CHECK(screen.rows == SX_CONSOLE_ROWS);

    CHECK(sx_console_scroll_view(c, 5) == 5);
    CHECK(sx_console_view_offset(c) == 5);
    CHECK(sx_console_copy(c, &screen));
    CHECK(strcmp(screen_row(&screen, 0), "L11") == 0);
    CHECK(strcmp(screen_row(&screen, 5), "L16") == 0);
    CHECK(strcmp(screen_row(&screen, 24), "L35") == 0);
    CHECK(!screen.state.cursor_visible); /* the cursor is not in a page of the past */

    /* Up past the oldest line stops at it. */
    CHECK(sx_console_scroll_view(c, 100) == 16);
    (void)sx_console_copy(c, &screen);
    CHECK(strcmp(screen_row(&screen, 0), "L00") == 0);

    /* Output while scrolled back keeps the same lines in view. */
    write_str(c, "L40\r\n");
    CHECK(sx_console_history_lines(c) == 17);
    CHECK(sx_console_view_offset(c) == 17);
    (void)sx_console_copy(c, &screen);
    CHECK(strcmp(screen_row(&screen, 0), "L00") == 0);

    /* Down past the screen stops at it, and the live screen comes back whole. */
    CHECK(sx_console_scroll_view(c, -100) == 0);
    CHECK(sx_console_copy(c, &screen));
    CHECK(strcmp(screen_row(&screen, 0), "L17") == 0);
    CHECK(strcmp(screen_row(&screen, 23), "L40") == 0);
    CHECK(strcmp(screen_row(&screen, 24), "") == 0);
    sx_console_destroy(c);

    /* The history keeps SX_CONSOLE_HISTORY lines; older ones are dropped. */
    c = sx_console_create();
    for (int i = 0; i < SX_CONSOLE_HISTORY + 100; i++)
    {
        snprintf(line, sizeof line, "M%04d\r\n", i);
        write_str(c, line);
    }
    CHECK(sx_console_history_lines(c) == SX_CONSOLE_HISTORY);
    CHECK(sx_console_scroll_view(c, SX_CONSOLE_HISTORY) == SX_CONSOLE_HISTORY);
    (void)sx_console_copy(c, &screen);
    /* 2100 lines and the cursor line: 2076 rolled off, the last 1000 kept, the oldest M1076. */
    snprintf(line, sizeof line, "M%04d", (SX_CONSOLE_HISTORY + 100 + 1) - SX_CONSOLE_ROWS - SX_CONSOLE_HISTORY);
    CHECK(strcmp(screen_row(&screen, 0), line) == 0);
    CHECK(sx_console_history_lines(NULL) == 0 && sx_console_scroll_view(NULL, 1) == 0);
    sx_console_destroy(c);
}

const TestCase console_tests[] = {
    {"console_scrollback", test_console_scrollback},
    {"console_output_log", test_console_output_log},
    {"console_read_grid_keeps_changed", test_console_read_grid_keeps_changed},
    {"console_wait_change", test_console_wait_change},
    {"console_cr_lf", test_console_cr_lf},
    {"console_lf_keeps_column", test_console_lf_keeps_column},
    {"console_text_lines", test_console_text_lines},
    {"console_parity_and_control", test_console_parity_and_control},
    {"console_scrolls", test_console_scrolls},
    {"console_wraps_full_line", test_console_wraps_full_line},
    {"console_escape_sequences", test_console_escape_sequences},
    {"console_answers", test_console_answers},
    {"console_vt100_rows", test_console_vt100_rows},
    {"console_set_model", test_console_set_model},
    {"console_put_bytes", test_console_put_bytes},
    {"console_host_keys", test_console_host_keys},
    {"console_edit_keys_by_owner", test_console_edit_keys_by_owner},
    {"console_put_key_while_program_runs", test_console_put_key_while_program_runs},
    {"console_reader_waiting", test_console_reader_waiting},
    {"console_tdv_key", test_console_tdv_key},
    {"console_vk_at_prompt", test_console_vk_at_prompt},
    {"console_language", test_console_language},
    {"console_keymap", test_console_keymap},
    {"console_plain_keymap", test_console_plain_keymap},
    {"console_selection", test_console_selection},
    {"console_paste", test_console_paste},
    {"console_paste_long", test_console_paste_long},
    {"console_pixels", test_console_pixels},
    {"console_keys_in_order", test_console_keys_in_order},
    {"console_full_buffer_loses_key", test_console_full_buffer_loses_key},
    {"console_read_waits_for_key", test_console_read_waits_for_key},
    {"console_close_wakes_reader", test_console_close_wakes_reader},
    {NULL, NULL},
};
