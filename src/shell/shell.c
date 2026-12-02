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
 * The line is edited by line_editor.c and drawn here after every key: CR, the prompt, the
 * line, blanks over what is left of a longer line drawn before, then BS back to the cursor.
 * BS moves the console cursor left without erasing (console.h).
 *
 * Texts that are sintranx's own, not SINTRAN III's, and are to be replaced by what lane 2
 * prints (src/docs/BUGS.md S4): the answer for a command not built yet, and the answer for a
 * name that is no command.
 */
#include "shell.h"

#include <stdio.h>
#include <string.h>

#include "command_lookup.h"
#include "commands_table.h"
#include "line_editor.h"

#define PROMPT "@"
#define COLS   80

static void put_text(SxConsole *con, const char *text)
{
    (void)sx_console_write(con, text, strlen(text));
}

static void put_n(SxConsole *con, char ch, size_t n)
{
    char buf[COLS];
    while (n > 0)
    {
        size_t k = (n < sizeof buf) ? n : sizeof buf;
        memset(buf, ch, k);
        (void)sx_console_write(con, buf, k);
        n -= k;
    }
}

/* Draw the line; drawn_len is how long the line drawn last time was, and is updated. */
static void redraw(SxConsole *con, const SxEditor *ed, size_t *drawn_len)
{
    put_text(con, "\r" PROMPT);
    (void)sx_console_write(con, ed->text, ed->len);
    size_t blanks = (*drawn_len > ed->len) ? *drawn_len - ed->len : 0;
    put_n(con, ' ', blanks);
    put_n(con, '\b', blanks + (ed->len - ed->pos));
    *drawn_len = ed->len;
}

/* The candidates of a double TAB, in columns. */
static void show_candidates(SxConsole *con, const SxEditor *ed)
{
    size_t width = 0;
    for (size_t i = 0; i < ed->cand_count; i++)
    {
        size_t n = strlen(ed->cands[i]);
        width = (n > width) ? n : width;
    }
    width += 2;
    size_t per_row = (width < COLS) ? (COLS - 1) / width : 1;
    put_text(con, "\r\n");
    for (size_t i = 0; i < ed->cand_count; i++)
    {
        put_text(con, ed->cands[i]);
        bool row_end = ((i + 1) % per_row == 0) || (i + 1 == ed->cand_count);
        if (row_end)
        {
            put_text(con, "\r\n");
        }
        else
        {
            put_n(con, ' ', width - strlen(ed->cands[i]));
        }
    }
}

/* Completion source: the command names the word abbreviates. Programs in the directory join
 * them once the file system is in the core (src/docs/PLAN.md). */
static size_t complete_commands(void *ctx, const char *word, bool first, const char **out,
                                size_t max)
{
    (void)ctx;
    if (!first)
    {
        return 0; /* file names: not until the file system exists */
    }
    size_t n = 0;
    for (size_t i = 0; i < g_sx_command_count; i++)
    {
        if (word[0] == '\0' || sx_command_matches(word, g_sx_command_names[i]) != 0)
        {
            if (n < max)
            {
                out[n] = g_sx_command_names[i];
            }
            n++;
        }
    }
    return n;
}

/* Copy the command word of line into word: leading '@' and blanks are skipped, the word ends
 * at a blank or a comma (the parameter separators of the SINTRAN III Users Guide). */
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

/* The text after the command word: blanks and one comma skipped. */
static const char *args_after_word(const char *line)
{
    while (*line == ' ' || *line == '@')
    {
        line++;
    }
    while (*line != '\0' && *line != ' ' && *line != ',')
    {
        line++;
    }
    while (*line == ' ')
    {
        line++;
    }
    if (*line == ',')
    {
        line++;
    }
    return line;
}

/* Run the program the word names, if there is one. Returns false when there is none. */
static bool run_program(SxConsole *con, SxRunner *runner, SxSession *session, const char *word,
                        const char *line)
{
    if (runner == NULL || session == NULL)
    {
        return false;
    }
    char path[1024];
    const SxProgKind kind = sx_program_find(sx_runner_root(runner), word, path, sizeof path);
    if (kind == SX_PROG_NONE)
    {
        return false;
    }
    static _Thread_local char msg[8192];
    if (sx_run_program(runner, session, kind, path, args_after_word(line), msg, sizeof msg) != 0)
    {
        put_text(con, "\r\n");
        put_text(con, msg);
        put_text(con, "\r\n");
    }
    return true;
}

/* A command: carried out by ndmonlib when it has it (sx_session_command); otherwise the
 * shell says it is not built. The parameter text is what follows the command word, without
 * the commas or spaces after the word. */
static void run_command(SxConsole *con, SxRunner *runner, SxSession *session,
                        const char *command, const char *line)
{
    char msg[SX_EDIT_MAX + 600];
    char why[512];
    const char *params = args_after_word(line);
    while (*params == ',' || *params == ' ')
    {
        params++;
    }
    const int rc = sx_session_command(runner, session, command, params, why, sizeof why);
    if (rc == 1)
    {
        (void)snprintf(msg, sizeof msg, "%s: not in sintranx yet\r\n", command);
        put_text(con, msg);
    }
    else if (rc < 0)
    {
        (void)snprintf(msg, sizeof msg, "%s: not done: %s\r\n", command, why);
        put_text(con, msg);
    }
}

static void run_line(SxConsole *con, SxRunner *runner, SxSession *session, const char *line)
{
    char word[SX_EDIT_MAX + 1];
    char msg[SX_EDIT_MAX + 128];
    command_word(line, word, sizeof word);
    if (word[0] == '\0')
    {
        return;
    }
    int idx = sx_command_lookup(word, g_sx_command_names, g_sx_command_count);
    if (idx == SX_LOOKUP_AMBIGUOUS)
    {
        put_text(con, "AMBIGUOUS\r\n"); /* the SINTRAN III Users Guide's answer */
    }
    else if (idx == SX_LOOKUP_NONE && run_program(con, runner, session, word, line))
    {
        /* the program ran */
    }
    else if (idx == SX_LOOKUP_NONE)
    {
        (void)snprintf(msg, sizeof msg, "%s: no such command or program\r\n", word);
        put_text(con, msg);
    }
    else
    {
        run_command(con, runner, session, g_sx_command_names[idx], line);
    }
}

int sx_shell_run(SxConsole *con, SxRunner *runner, SxSession *session)
{
    if (con == NULL)
    {
        return -1;
    }
    static _Thread_local SxEditor ed; /* large (the history): not on the thread's stack */
    sx_editor_init(&ed, complete_commands, NULL);
    for (;;)
    {
        /* A program can end in the middle of a line (its last output had no CR LF). The prompt
         * then starts on a new line, so the redraw's CR does not write over that output. What
         * SINTRAN III itself does here is not measured. */
        if (sx_console_column(con) > 0)
        {
            put_text(con, "\r\n");
        }
        sx_editor_begin(&ed);
        size_t drawn = 0;
        redraw(con, &ed, &drawn);
        SxEditResult res = SX_EDIT_MORE;
        while (res != SX_EDIT_DONE)
        {
            int key = sx_console_read_key(con);
            if (key < 0)
            {
                return 0; /* the window closed */
            }
            res = sx_editor_key(&ed, key);
            if (res == SX_EDIT_LIST)
            {
                show_candidates(con, &ed);
                drawn = 0;
            }
            redraw(con, &ed, &drawn);
        }
        put_text(con, "\r\n");
        run_line(con, runner, session, ed.text);
        sx_session_line_done(session); /* NULL session: nothing */
    }
}
