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
#include <string.h>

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
    CHECK(row == 0 && col == SX_CONSOLE_COLS - 1); /* drawn on the last column */
    write_str(c, "y");
    CHECK(strcmp(row_text(c, 1, &col, &row), "y") == 0);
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

const TestCase console_tests[] = {
    {"console_read_grid_keeps_changed", test_console_read_grid_keeps_changed},
    {"console_wait_change", test_console_wait_change},
    {"console_cr_lf", test_console_cr_lf},
    {"console_lf_keeps_column", test_console_lf_keeps_column},
    {"console_parity_and_control", test_console_parity_and_control},
    {"console_scrolls", test_console_scrolls},
    {"console_wraps_full_line", test_console_wraps_full_line},
    {"console_keys_in_order", test_console_keys_in_order},
    {"console_full_buffer_loses_key", test_console_full_buffer_loses_key},
    {"console_read_waits_for_key", test_console_read_waits_for_key},
    {"console_close_wakes_reader", test_console_close_wakes_reader},
    {NULL, NULL},
};
