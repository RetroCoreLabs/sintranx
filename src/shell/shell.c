/*
 * shell.c - the sintranx command line (see shell.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Texts that are sintranx's own, not SINTRAN III's, and are to be replaced by what lane 2
 * prints (src/docs/BUGS.md S2, S4): the line end written after RETURN, the answer for a
 * command not built yet, and the answer for a name that is no command.
 */
#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "command_lookup.h"
#include "commands_table.h"
#include "line_input.h"

static void echo_to_console(void *ctx, const char *bytes, size_t len)
{
    (void)sx_console_write((SxConsole *)ctx, bytes, len);
}

static void put_text(SxConsole *con, const char *text)
{
    (void)sx_console_write(con, text, strlen(text));
}

/* Copy the command word of line into word: leading '@' and blanks are skipped, the word ends
 * at a blank or a comma (the parameter separators of the Users Guide). */
static void command_word(const char *line, char *word, size_t size)
{
    while (*line == ' ' || *line == '@')
    {
        line++;
    }
    size_t n = 0;
    while (line[n] != '\0' && line[n] != ' ' && line[n] != ',' && n + 1 < size)
    {
        word[n] = line[n];
        n++;
    }
    word[n] = '\0';
}

static void run_line(SxConsole *con, const char *line)
{
    char word[SX_LINE_MAX + 1];
    char msg[SX_LINE_MAX + 128];
    command_word(line, word, sizeof word);
    if (word[0] == '\0')
    {
        return;
    }
    int idx = sx_command_lookup(word, g_sx_command_names, g_sx_command_count);
    if (idx == SX_LOOKUP_AMBIGUOUS)
    {
        put_text(con, "AMBIGUOUS\r\n"); /* the Users Guide's text; layout not measured (S2) */
    }
    else if (idx == SX_LOOKUP_NONE)
    {
        (void)snprintf(msg, sizeof msg,
                       "%s: no such command; running programs is not in sintranx yet\r\n", word);
        put_text(con, msg);
    }
    else
    {
        (void)snprintf(msg, sizeof msg, "%s: not in sintranx yet\r\n", g_sx_command_names[idx]);
        put_text(con, msg);
    }
}

int sx_shell_run(SxConsole *con)
{
    if (con == NULL)
    {
        return -1;
    }
    SxLine line;
    for (;;)
    {
        put_text(con, "@");
        sx_line_clear(&line);
        SxLineState state = SX_LINE_MORE;
        while (state == SX_LINE_MORE)
        {
            int key = sx_console_read_key(con);
            if (key < 0)
            {
                return 0; /* the window closed */
            }
            state = sx_line_key(&line, (uint8_t)key, echo_to_console, con);
        }
        put_text(con, "\r\n"); /* not measured (S2) */
        run_line(con, line.text);
    }
}
