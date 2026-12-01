/*
 * test_shell.c - line editing, command lookup and the command loop (src/shell).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <string.h>

#include "command_lookup.h"
#include "commands_table.h"
#include "console.h"
#include "line_input.h"
#include "shell.h"
#include "test.h"

/* The Users Guide's own example (ND-60.050.06, "The Second Command"): the two commands
 * LOAD-BINARY and LIST-FILE. */
static const char *const GUIDE_NAMES[] = {"LOAD-BINARY", "LIST-FILE"};

static void test_lookup_guide_examples(void)
{
    const size_t n = 2;
    CHECK(sx_command_lookup("LOAD", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LOAD-B", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("L-BINARY", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LO-BI", GUIDE_NAMES, n) == 0);
    CHECK(sx_command_lookup("LIST-FI", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("L-FIL", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("LI-FI", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("L", GUIDE_NAMES, n) == SX_LOOKUP_AMBIGUOUS);
}

static void test_lookup_case_and_misses(void)
{
    const size_t n = 2;
    CHECK(sx_command_lookup("li-fi", GUIDE_NAMES, n) == 1);
    CHECK(sx_command_lookup("LIST-FILE-X", GUIDE_NAMES, n) == SX_LOOKUP_NONE); /* too many parts */
    CHECK(sx_command_lookup("LIX", GUIDE_NAMES, n) == SX_LOOKUP_NONE);
    CHECK(sx_command_lookup("", GUIDE_NAMES, n) == SX_LOOKUP_NONE);
    CHECK(sx_command_lookup(NULL, GUIDE_NAMES, n) == SX_LOOKUP_NONE);
}

static void test_lookup_full_name_wins(void)
{
    /* "CC" is the full name CC and also the start of CC-LONGER: the full name is taken, not
     * AMBIGUOUS (the rule of BUGS.md S3, not yet measured). */
    static const char *const names[] = {"CC-LONGER", "CC"};
    CHECK(sx_command_lookup("CC", names, 2) == 1);
}

static void test_lookup_real_table(void)
{
    int i = sx_command_lookup("LI-FI", g_sx_command_names, g_sx_command_count);
    CHECK(i >= 0 && strcmp(g_sx_command_names[i], "LIST-FILES") == 0);
    i = sx_command_lookup("DEL-FILE", g_sx_command_names, g_sx_command_count);
    CHECK(i >= 0 && strcmp(g_sx_command_names[i], "DELETE-FILE") == 0);
    CHECK(g_sx_command_count == 184u);
}

typedef struct
{
    char out[64];
    size_t len;
} EchoBuf;

static void echo_into(void *ctx, const char *bytes, size_t len)
{
    EchoBuf *b = (EchoBuf *)ctx;
    for (size_t i = 0; i < len && b->len + 1 < sizeof b->out; i++)
    {
        b->out[b->len] = bytes[i];
        b->len++;
    }
    b->out[b->len] = '\0';
}

static SxLineState type_text(SxLine *line, const char *keys, EchoBuf *echo)
{
    SxLineState st = SX_LINE_MORE;
    for (const char *k = keys; *k != '\0'; k++)
    {
        st = sx_line_key(line, (uint8_t)*k, echo_into, echo);
    }
    return st;
}

static void test_line_ctrl_a(void)
{
    SxLine line;
    EchoBuf echo = {{0}, 0};
    sx_line_clear(&line);
    CHECK(type_text(&line, "ABX\001C", &echo) == SX_LINE_MORE);
    CHECK(strcmp(line.text, "ABC") == 0);
    CHECK(strcmp(echo.out, "ABX\001C") == 0); /* ctrl-A echoed as 001 (50B measurement) */
}

static void test_line_ctrl_a_empty_and_ctrl_q(void)
{
    SxLine line;
    EchoBuf echo = {{0}, 0};
    sx_line_clear(&line);
    (void)type_text(&line, "\001", &echo);
    CHECK(line.len == 0 && echo.len == 0); /* nothing to take back, nothing echoed */
    (void)type_text(&line, "LIST\021DEL", &echo);
    CHECK(strcmp(line.text, "DEL") == 0);
    CHECK(type_text(&line, "\r", &echo) == SX_LINE_DONE);
}

static void test_line_parity_and_control(void)
{
    SxLine line;
    EchoBuf echo = {{0}, 0};
    sx_line_clear(&line);
    const char keys[] = {(char)0301, 0x02, 0x7F, 'B', '\0'}; /* A with parity, ^B, DEL, B */
    (void)type_text(&line, keys, &echo);
    CHECK(strcmp(line.text, "AB") == 0);
}

static void test_line_full(void)
{
    SxLine line;
    sx_line_clear(&line);
    for (int i = 0; i < SX_LINE_MAX + 5; i++)
    {
        (void)sx_line_key(&line, 'x', NULL, NULL);
    }
    CHECK(line.len == SX_LINE_MAX);
    CHECK(line.text[SX_LINE_MAX] == '\0');
}

/* Row `row` of the console grid without trailing blanks. */
static const char *grid_row(SxConsole *c, int row)
{
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    static char line[SX_CONSOLE_COLS + 1];
    int col;
    int cur_row;
    (void)sx_console_snapshot(c, grid, &col, &cur_row);
    memcpy(line, grid[row], SX_CONSOLE_COLS);
    int n = SX_CONSOLE_COLS;
    while (n > 0 && line[n - 1] == ' ')
    {
        n--;
    }
    line[n] = '\0';
    return line;
}

static void test_shell_session(void)
{
    SxConsole *c = sx_console_create();
    const char *keys = "li-fi\rL\rFOO,1\r\r";
    for (const char *k = keys; *k != '\0'; k++)
    {
        CHECK(sx_console_put_key(c, (uint8_t)*k) == 0);
    }
    sx_console_close(c); /* the shell reads the keys typed, then ends */
    CHECK(sx_shell_run(c) == 0);
    CHECK(strcmp(grid_row(c, 0), "@li-fi") == 0);
    CHECK(strcmp(grid_row(c, 1), "LIST-FILES: not in sintranx yet") == 0);
    CHECK(strcmp(grid_row(c, 2), "@L") == 0);
    CHECK(strcmp(grid_row(c, 3), "AMBIGUOUS") == 0);
    CHECK(strcmp(grid_row(c, 4), "@FOO,1") == 0);
    CHECK(strcmp(grid_row(c, 5), "FOO: no such command; running programs is not in sintranx yet") ==
          0);
    CHECK(strcmp(grid_row(c, 6), "@") == 0); /* empty line: just a new prompt */
    CHECK(strcmp(grid_row(c, 7), "@") == 0);
    sx_console_destroy(c);
}

const TestCase shell_tests[] = {
    {"lookup_guide_examples", test_lookup_guide_examples},
    {"lookup_case_and_misses", test_lookup_case_and_misses},
    {"lookup_full_name_wins", test_lookup_full_name_wins},
    {"lookup_real_table", test_lookup_real_table},
    {"line_ctrl_a", test_line_ctrl_a},
    {"line_ctrl_a_empty_and_ctrl_q", test_line_ctrl_a_empty_and_ctrl_q},
    {"line_parity_and_control", test_line_parity_and_control},
    {"line_full", test_line_full},
    {"shell_session", test_shell_session},
    {NULL, NULL},
};
