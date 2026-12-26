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
 * The line is edited by line_editor.c, SINTRAN III's EDIT (S3IMED 026060) with PC keys on top.
 * For a key EDIT handles, the shell writes exactly what EDIT prints (the editor's echo): each
 * typed character once, as SINTRAN III echoes it (lane 2, the .expected folders in
 * src/tests/bak-corpus; src/docs/BUGS.md S32), and the ^ _ \ % < > of the control keys. Any PC
 * edit (cursor keys, history, completion, a change inside the line) draws the line again: CR,
 * the prompt, the line, blanks over what is left of a longer line drawn before, then BS back to
 * the cursor. BS moves the console cursor left without erasing (console.h). A line is drawn on
 * one row; past column 80 the console overwrites the last column (TDV EOL STOP, console.h).
 *
 * Who gets TAB (SINTRAN's tab stops or the PC's completion) is the setting
 * SINTRANX/settings/LINE-EDITOR.json, read when the shell starts.
 *
 * Texts that are sintranx's own, not SINTRAN III's, and are to be replaced by what lane 2
 * prints (src/docs/BUGS.md S4): the answer for a command not built yet, and the answer for a
 * name that is no command.
 */
#include "sx_host.h"
#include "shell.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "cJSON.h"
#include "command_lookup.h"
#include "desktop_setting.h"
#include "commands_table.h"
#include "line_editor.h"
#include "mon_command_line.h"
#include "mon_mode.h"
#include "mon_rt_loader.h"
#include "mon_session.h" /* MonSession.logged_in: logged_out_by_program */
#include "own_commands.h"
#include "sx_help.h"
#include "tad.h"

#define PROMPT "@"
#define COLS   80

static void put_text(SxConsole *con, const char *text)
{
    (void)sx_console_write(con, text, strlen(text));
}

/* One of sintranx's own texts: into the MODE job's output when a job runs (as ndmonlib does with
 * its texts, mon_mode.h), else into the window. */
static void say(SxConsole *con, SxRunner *runner, SxSession *session, const char *text)
{
    if (sx_session_write_text(runner, session, text) != 1)
    {
        put_text(con, text);
    }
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

/* Draw the line after its prompt; drawn_len is how long the line drawn last time was, and is
 * updated. */
static void redraw(SxConsole *con, const char *prompt, const SxEditor *ed, size_t *drawn_len)
{
    /* SINTRAN III prints the @ at the start of the line with no CR before it (lane 2: CR LF then
     * @ after a program); the CR is only for drawing the line again over itself. */
    if (sx_console_column(con) > 0)
    {
        put_text(con, "\r");
    }
    put_text(con, prompt);
    (void)sx_console_write(con, ed->e->text, ed->e->len);
    size_t blanks = (*drawn_len > ed->e->len) ? *drawn_len - ed->e->len : 0;
    put_n(con, ' ', blanks);
    put_n(con, '\b', blanks + (ed->e->len - ed->e->pos));
    *drawn_len = ed->e->len;
}

static void show_candidates(SxConsole *con, const SxEditor *ed);

/* Show what one key did to the line (S32). before, before_len and before_pos are the line and
 * cursor before the key; prompt and drawn_len are as for redraw. */
static void echo_key(SxConsole *con, const char *prompt, const SxEditor *ed, SxEditResult res,
                     const char *before, size_t before_len, size_t before_pos, size_t *drawn_len)
{
    if (ed->e->echoed)
    {
        /* EDIT works at the end of the line: when the cursor stood inside it, the rest of the
         * line is written first, which moves the console cursor to the end. */
        if (before_pos < before_len)
        {
            (void)sx_console_write(con, &before[before_pos], before_len - before_pos);
        }
        (void)sx_console_write(con, ed->e->echo, ed->e->echo_len);
        /* What stands on the row after the prompt now, for the next redraw's blanks. */
        size_t col = before_len;
        size_t extent = (*drawn_len > before_len) ? *drawn_len : before_len;
        for (size_t i = 0; i < ed->e->echo_len; i++)
        {
            const unsigned char ch = (unsigned char)ed->e->echo[i];
            if (ch == '\b')
            {
                col = (col > 0) ? col - 1 : 0;
            }
            else if (ch == '\r')
            {
                col = 0;
            }
            else if (ch == '\n')
            {
                extent = 0; /* a new row */
            }
            else if (ch >= 040)
            {
                col++;
                extent = (col > extent) ? col : extent;
            }
        }
        *drawn_len = extent;
        return;
    }
    const bool was_at_end = (before_pos == before_len);
    const bool same_start = (memcmp(before, ed->e->text,
                                    (before_len < ed->e->len) ? before_len : ed->e->len) == 0);
    if (res == SX_EDIT_LIST)
    {
        show_candidates(con, ed);
        *drawn_len = 0;
        redraw(con, prompt, ed, drawn_len);
    }
    else if (ed->e->len == before_len && ed->e->pos == before_pos && same_start)
    {
        /* nothing changed (RETURN, or a key that was not taken): nothing to echo */
    }
    else if (was_at_end && ed->e->len == before_len + 1 && ed->e->pos == ed->e->len && same_start)
    {
        (void)sx_console_write(con, &ed->e->text[before_len], 1); /* one key, echoed once */
        *drawn_len = ed->e->len;
    }
    else if (was_at_end && ed->e->len + 1 == before_len && ed->e->pos == ed->e->len && same_start)
    {
        put_text(con, "\b \b"); /* the last character taken off */
        *drawn_len = ed->e->len;
    }
    else
    {
        redraw(con, prompt, ed, drawn_len);
    }
}

/* The candidates of a double TAB, in columns. */
#define MON_LOG_WORD "MON-LOG" /* before a program: a monitor-call log of that run */

/* SINTRAN III's command that ends a network line's session. */
#define LOGOUT_COMMAND "LOGOUT"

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

#define PROG_NAMES_MAX 256 /* program names kept for one TAB (SX_CANDS_MAX) */
#define PROG_NAME_LEN  64

/* Add the NAME of every NAME.PROG in dir that starts with word and is not yet in names. */
static size_t add_programs(const char *dir, const char *word, char (*names)[PROG_NAME_LEN],
                           size_t n, size_t *total)
{
    DIR *d = opendir(dir);
    if (d == NULL)
    {
        return n;
    }
    const size_t wlen = strlen(word);
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        const char *dot = strrchr(e->d_name, '.');
        if (dot == NULL || strcasecmp(dot, ".PROG") != 0)
        {
            continue;
        }
        const size_t len = (size_t)(dot - e->d_name);
        if (len == 0 || len >= PROG_NAME_LEN || len < wlen ||
            strncasecmp(e->d_name, word, wlen) != 0)
        {
            continue;
        }
        char name[PROG_NAME_LEN];
        for (size_t i = 0; i < len; i++)
        {
            name[i] = (char)toupper((unsigned char)e->d_name[i]);
        }
        name[len] = '\0';
        bool seen = false;
        for (size_t i = 0; i < n && !seen; i++)
        {
            seen = (strcmp(names[i], name) == 0);
        }
        if (seen)
        {
            continue;
        }
        (*total)++;
        if (n < PROG_NAMES_MAX)
        {
            memcpy(names[n], name, len + 1);
            n++;
        }
    }
    (void)closedir(d);
    return n;
}

size_t sx_shell_program_names(const char *root, const char *user, const char *word,
                              const char **out, size_t max)
{
    static _Thread_local char names[PROG_NAMES_MAX][PROG_NAME_LEN];
    if (root == NULL || word == NULL || out == NULL)
    {
        return 0;
    }
    size_t n = 0;
    size_t total = 0;
    char dir[PATH_MAX];
    if (user != NULL && user[0] != '\0' && strcasecmp(user, "SYSTEM") != 0)
    {
        /* The user's folder is the user name in upper case (ndmonlib mon_translate_path). */
        char up[PROG_NAME_LEN];
        size_t i = 0;
        for (; user[i] != '\0' && i < sizeof up - 1; i++)
        {
            up[i] = (char)toupper((unsigned char)user[i]);
        }
        up[i] = '\0';
        (void)snprintf(dir, sizeof dir, "%s/%s", root, up);
        n = add_programs(dir, word, names, n, &total);
    }
    (void)snprintf(dir, sizeof dir, "%s/SYSTEM", root);
    n = add_programs(dir, word, names, n, &total);
    for (size_t i = 0; i < n && i < max; i++)
    {
        out[i] = names[i];
    }
    return total;
}

/* Where TAB looks for programs: the runner's root and the session's user. */
typedef struct
{
    SxRunner *runner;
    SxSession *session;
} CompleteCtx;

/* Completion source: the command names the word abbreviates, then the programs a bare name
 * would start (sx_shell_program_names). */
static size_t complete_commands(void *ctx, const char *word, bool first, const char **out,
                                size_t max)
{
    if (!first)
    {
        return 0; /* parameters (file names): not offered */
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
    const CompleteCtx *c = ctx;
    if (c != NULL && c->runner != NULL)
    {
        const char *user = (c->session != NULL) ? sx_session_user(c->session) : NULL;
        const size_t room = (n < max) ? max - n : 0;
        n += sx_shell_program_names(sx_runner_root(c->runner), user, word, &out[(n < max) ? n : max],
                                    room);
    }
    return n;
}

/* Copy the command word of line into word: a leading '@' and blanks after it are skipped, the
 * word ends at a blank or a comma (the parameter separators of the SINTRAN III Users Guide).
 * A line whose first character is a blank has no command word: lane 2 prints the line end and
 * an empty line for " LIST-FILES A,TERMINAL" and runs nothing (src/tests/bak-corpus
 * second.expected/07.out, src/docs/BUGS.md S33). */
static void command_word(const char *line, char *word, size_t size)
{
    word[0] = '\0';
    if (*line == ' ')
    {
        return;
    }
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

#define PROGRAM_MSG_MAX 8192 /* a program's stop or dump text */

/* The error device's report of the last program's fault, printed after the next @ (lane 2 prints
 * it there on terminal 1, the console; sx_session_error_report); "" none. One per shell thread. */
static _Thread_local char error_report[512];

/* True when the terminal's session is no longer logged in: a program logged it out through 70B
 * LOGOUT (ndmonlib mon_command_logout, then the program ended). Lane 2 (nd-lang probe MPBS,
 * docs/measurements/lane-b-round7-2026-12-14.md section 5): after the time line and --EXIT--
 * nothing more, no CR LF and no @; ESCAPE then gave the header and ENTER. */
static bool logged_out_by_program(SxSession *session)
{
    const MonSession *m = (session != NULL) ? sx_session_mon(session) : NULL;
    return m != NULL && !m->logged_in;
}

/* The program's end text was written whole by ndmonlib, the command loop's CR LF before the @
 * included (MonLastError.end_tail_written: ILLEGAL MONITOR CALL). Lane 2 on terminal 2 for
 * UE-PSERVER-C03 gave "    105", CR LF, CR LF, "@" (nd-lang
 * docs/measurements/mon36-lane2-2026-12-14.md section 2); with the loop's CR LF added here too
 * there was one CR LF more. */
static bool end_written_by_ndmonlib(SxSession *session)
{
    const MonSession *m = (session != NULL) ? sx_session_mon(session) : NULL;
    return m != NULL && m->last_error.end_tail_written;
}

static void program_said(SxConsole *con, SxRunner *runner, SxSession *session, int ran, bool end_crlf,
                         const char *msg);

/* Run the program the word names, if there is one. Returns false when there is none. */
static bool run_program(SxConsole *con, SxRunner *runner, SxSession *session, const char *word,
                        const char *line)
{
    if (runner == NULL || session == NULL)
    {
        return false;
    }
    (void)word;
    char path[1024];
    const char *args = "";
    char why[512];
    static _Thread_local char msg[PROGRAM_MSG_MAX];
    /* SINTRAN III's own lookup (ndmonlib): the user's files, then SYSTEM's; no type is :PROG.
     * A refusal (NO SUCH FILE NAME, AMBIGUOUS FILE NAME) is printed by ndmonlib. */
    const int found = sx_session_program(runner, session, line, path, sizeof path, &args, why,
                                         sizeof why);
    if (found == 0)
    {
        return true;
    }
    if (found < 0)
    {
        (void)snprintf(msg, sizeof msg, "program name: not done: %s\r\n", why);
        say(con, runner, session, msg);
        return true;
    }
    const char *dot = strrchr(path, '.');
    if (found == 1 && dot != NULL && strcasecmp(dot, ".BPUN") == 0)
    {
        /* SINTRAN III starts a :BPUN only with LOAD-BINARY (S3CP 071001B): the preamble's start
         * after 125001B, the action word never read. So a :BPUN found here is read and started
         * that way, with LOAD-BINARY's texts, in the terminal's kept memory (BUGS S98; nd-lang
         * docs/measurements/bpun-start-s98-2026-12-13.md). The rest of the line is not used, as
         * LOAD-BINARY LBA X ignored X on lane 2. */
        const int read = sx_session_found_bpun(runner, session, path, why, sizeof why);
        bool start = false;
        uint16_t address = 0;
        if (read < 0 || (read == 1 && sx_session_binary(session, &start, &address, why, sizeof why) != 0))
        {
            (void)snprintf(msg, PROGRAM_MSG_MAX, "program name: not done: %s\r\n", why);
            say(con, runner, session, msg);
            return true;
        }
        if (read == 0 || !start)
        {
            return true; /* END OF FILE or CHECKSUM ERROR: printed by ndmonlib, not started */
        }
        /* The host path names the program's record and its dump, as for a loaded :PROG */
        const int ran = sx_run_binary(runner, session, path, address, msg, sizeof msg);
        program_said(con, runner, session, ran, true, msg);
        return true;
    }
    const int ran = (found == 2) ? sx_run_subsystem(runner, session, args, msg, sizeof msg)
                                 : sx_run_program(runner, session, path, args, msg, sizeof msg);
    /* CR LF before the @ after a :PROG and after a reentrant subsystem alike: lane 2 printed the empty line
     * after WP-PRINT run both ways (nd-lang core round 41). */
    program_said(con, runner, session, ran, found == 1 || found == 2, msg);
    return true;
}

/* What the shell prints after a program's run: ran is sx_run_program's answer, msg its text;
 * end_crlf: CR LF after the program's own end (below). */
static void program_said(SxConsole *con, SxRunner *runner, SxSession *session, int ran, bool end_crlf,
                         const char *msg)
{
    if (ran == 0 && end_crlf && !logged_out_by_program(session) && !end_written_by_ndmonlib(session))
    {
        /* After the program's MON 0B, SINTRAN III's command loop prints CR LF (S3IMED CRLF
         * 026750: 2B of 215B and 012B at P=027011B) and then the @. Lane-2 MON trace after EXIT at
         * COS-CONN-TO-E02's C-T: (nd-lang docs/cosmos-coverage.md item 1): 0B, 122B, 122B, 123B,
         * 43B, 200B, then those two 2B, then 2B of the @. */
        say(con, runner, session, "\r\n");
    }
    if (ran == -2)
    {
        /* A user break: SINTRAN III's own text, as it is (BUGS S61). */
        say(con, runner, session, msg);
    }
    else if (ran != 0)
    {
        /* The run libraries' stop and dump texts end lines with LF alone (made for a host log);
         * on the terminal each line ends CR LF (BUGS S46). */
        static _Thread_local char lines[2u * PROGRAM_MSG_MAX];
        (void)sx_text_lines(msg, lines, sizeof lines);
        /* A text that starts with its own line end (the ERROR lines SINTRAN III prints: CR LF
         * first) gets no second one: lane 2 shows one empty line after the command, not two
         * (BUGS S75). */
        if (msg[0] != '\n')
        {
            say(con, runner, session, "\r\n");
        }
        say(con, runner, session, lines);
        say(con, runner, session, "\r\n");
        if (sx_session_error_report(session, msg, error_report, sizeof error_report) != 0)
        {
            error_report[0] = '\0';
        }
    }
    /* The report ndmonlib left for the error device (65B ErrorMessage, ndmonlib M173): lane 2 printed it
     * after the @ on terminal 1 (new-planc docs/measurements/p2-3-to-p2-7-lane2-2026-12-20.md, P2-4). Taken
     * after every program, so one left by a program is never printed after a later one. */
    static _Thread_local char mon_report[sizeof error_report];
    if (sx_session_take_mon_report(runner, session, mon_report, sizeof mon_report) == 0 &&
        error_report[0] == '\0')
    {
        (void)snprintf(error_report, sizeof error_report, "%s", mon_report);
    }
}

/* Reads a password: nothing is shown and nothing is kept in a history; BACKSPACE takes the last
 * character off, CR (or LF) ends it, other keys are ignored. Returns 0, or -1 when the window
 * closed. */
static int read_secret(SxConsole *con, char *out, size_t size)
{
    size_t n = 0;
    out[0] = '\0';
    for (;;)
    {
        const int key = sx_console_read_key(con);
        if (key < 0)
        {
            return -1;
        }
        if (key == '\r' || key == '\n')
        {
            put_text(con, "\r\n");
            return 0;
        }
        if ((key == 010 || key == 0177) && n > 0)
        {
            n--;
            out[n] = '\0';
        }
        else if (key >= 040 && key < 0177 && n + 1 < size)
        {
            out[n++] = (char)key;
            out[n] = '\0';
        }
    }
}

/* The line editor of the questions of this thread's terminal: the PC keys of the @ prompt, with
 * the earlier answers as its history. It is not the session's editor, so an answer never becomes
 * the old line of the next command. sx_shell_run makes it anew. */
static _Thread_local SxEditor s_answer;

/* Reads the answer to a question a command asks, edited with the same PC keys as the @ prompt:
 * arrows, Home, End, BACKSPACE, Delete, and up and down for the earlier answers. CR (or LF) ends
 * it; other control keys are ignored. prompt is the question as printed, NULL none: its last row
 * is drawn again with the line. Letters keep their case. Returns 0, -1 when the window closed, or
 * ANSWER_ESCAPE for a user break: the terminal's escape character with the escape function on
 * (sx_session_escape_break, the same test as at the @ prompt). Nothing is printed for the break
 * here; ask_questions prints it. */
#define ANSWER_ESCAPE 1
static int read_answer(SxConsole *con, SxRunner *runner, SxSession *session, const char *prompt,
                       char *out, size_t size)
{
    const char *shown = (prompt != NULL) ? prompt : "";
    const char *nl = strrchr(shown, '\n');
    shown = (nl != NULL) ? nl + 1 : shown;
    SxEditor *ed = &s_answer;
    sx_editor_begin(ed);
    size_t drawn = 0;
    out[0] = '\0';
    for (;;)
    {
        int key = sx_console_read_key(con);
        if (key < 0)
        {
            return -1;
        }
        key = (key == '\n') ? '\r' : key;
        if (key == 033 && runner != NULL && session != NULL &&
            sx_session_escape_break(runner, session, key) == 1)
        {
            return ANSWER_ESCAPE;
        }
        const bool printing = (key >= 040 && key < 0177);
        const bool room = (ed->e->len + 1 < size && ed->e->len < SX_EDIT_MAX);
        const bool editing = (key > 0377 || key == 010 || key == 0177 || key == '\r');
        if (!(printing && room) && !editing)
        {
            continue;
        }
        char before[SX_EDIT_TEXT];
        const size_t before_len = ed->e->len;
        const size_t before_pos = ed->e->pos;
        memcpy(before, ed->e->text, before_len + 1);
        const SxEditResult res = sx_editor_key(ed, key);
        if (res == SX_EDIT_DONE)
        {
            /* Whole: a printing key is only taken while len + 1 < size (room above). */
            const size_t len = (ed->e->len < size) ? ed->e->len : size - 1u;
            memcpy(out, ed->e->text, len);
            out[len] = '\0';
            put_text(con, "\r\n");
            return 0;
        }
        echo_key(con, shown, ed, res, before, before_len, before_pos, &drawn);
    }
}

/* The questions of a command (MON_COMMAND_ASK): ndmonlib's prompt is printed, the answer read and
 * given back, until the command is done or refused. The last result; ANSWER_GONE when the window
 * closed (the question is dropped). */
#define ANSWER_GONE (-100) /* no MON_COMMAND_ result has this value (mon_command.h) */
static int ask_questions(SxConsole *con, SxRunner *runner, SxSession *session, int rc,
                         MonCommandStep *step)
{
    char answer[SX_EDIT_MAX + 1];
    while (rc == MON_COMMAND_ASK && sx_session_mode_running(runner, session))
    {
        /* Inside a MODE job the answer is the job's next line; ndmonlib writes the prompt and
         * the echo (mon_mode.h mon_mode_question). */
        char *from_job = sx_session_mode_question(runner, session, step->prompt);
        if (from_job == NULL)
        {
            (void)sx_session_line_answer(runner, session, NULL, step);
            say(con, runner, session, "MODE: not carried out (the job's file has no line left for the "
                          "question)\r\n");
            return ANSWER_GONE;
        }
        rc = sx_session_line_answer(runner, session, from_job, step);
        free(from_job);
    }
    while (rc == MON_COMMAND_ASK)
    {
        put_text(con, step->prompt);
        const int got =
            step->secret ? read_secret(con, answer, sizeof answer)
                         : read_answer(con, runner, session, step->prompt, answer, sizeof answer);
        if (got == ANSWER_ESCAPE)
        {
            /* ESCAPE at the question: the command is dropped, CR LF, and the shell goes back to the
             * @ prompt. Lane 2, HELP's COMMAND: question: ESCAPE gave CR LF @, and the next line ran
             * as a command (nd-lang docs/measurements/silent-rows-2026-12-23.md, "The small text
             * differences"). A password question (read_secret) and the questions of other commands
             * were not measured; read_secret still skips the key. */
            (void)sx_session_line_answer(runner, session, NULL, step);
            put_text(con, "\r\n");
            return ANSWER_GONE;
        }
        if (got != 0)
        {
            (void)sx_session_line_answer(runner, session, NULL, step);
            return ANSWER_GONE;
        }
        rc = sx_session_line_answer(runner, session, answer, step);
        memset(answer, 0, sizeof answer); /* a password is not kept */
    }
    return rc;
}

/* HOLD (MON_COMMAND_WAIT): the wait runs on sintranx's clock in slices of 20 ms, the length of one SINTRAN III
 * basic time unit, and ends early at an ESCAPE typed on the terminal, as HOLD 40,2, HOLD 1,4, HOLD 40000,2 and
 * HOLD 65535,1 ended at ESCAPE on lane 2 (nd-lang docs/measurements/hold-2026-12-09.md). The ESCAPE is taken from
 * the keys; keys typed before it during the wait were not measured, and the wait ends with that named. Keys typed
 * during the wait without an ESCAPE stay for the next line. The window closing ends the wait, and nothing more is
 * printed. Returns mon_command_wait_end's result, or ANSWER_GONE. */
static int hold_wait(SxConsole *con, SxRunner *runner, SxSession *session, MonCommandStep *step)
{
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS]; /* only the change count is used */
    uint64_t seen = sx_console_read_grid(con, grid, NULL, NULL);
    const Uint64 end = SDL_GetTicks() + (Uint64)step->wait_ms;
    for (;;)
    {
        uint16_t keys[64];
        const size_t n = sx_console_peek_keys(con, keys, 64);
        size_t at = 0;
        while (at < n && at < 64 && keys[at] != 033)
        {
            at++;
        }
        if (at < n && at < 64)
        {
            if (at > 0)
            {
                (void)snprintf(step->why, sizeof step->why,
                               "HOLD: keys typed before an ESCAPE during the wait (not measured)");
                return MON_COMMAND_NOT_SUPPORTED;
            }
            (void)sx_console_poll_key(con); /* the ESCAPE */
            return sx_session_line_wait_end(runner, session, true, step);
        }
        const Uint64 now = SDL_GetTicks();
        if (now >= end)
        {
            return sx_session_line_wait_end(runner, session, false, step);
        }
        const int w = sx_console_wait_change(con, seen, (uint32_t)((end - now) < 20u ? (end - now) : 20u));
        if (w < 0)
        {
            return ANSWER_GONE; /* the window closed */
        }
        if (w == 0)
        {
            seen = sx_console_read_grid(con, grid, NULL, NULL);
        }
    }
}

/* MON_COMMAND_REMOTE: a LIST-FILES or COPY-FILE with a name on another system runs as a job in
 * ndmonlib. This terminal's thread waits for its end (run.h sx_session_line_remote_wait); the kernel
 * thread serves every other terminal and program meanwhile (ndmonlib BUGS.md M119). Keys typed
 * during the wait stay for the next line: what SINTRAN III does with ESCAPE here is not measured.
 * The window closing gives the job up and nothing more is printed (ANSWER_GONE). */
static bool console_gone(void *ctx)
{
    SxConsole *con = ctx;
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS]; /* only the change count is used */
    const uint64_t seen = sx_console_read_grid(con, grid, NULL, NULL);
    return sx_console_wait_change(con, seen, 0u) < 0;
}

static int remote_wait(SxConsole *con, SxRunner *runner, SxSession *session, MonCommandStep *step)
{
    const int rc = sx_session_line_remote_wait(runner, session, step, console_gone, con);
    return (rc == SX_REMOTE_GONE) ? ANSWER_GONE : rc;
}

/* The line without a session (the unit tests of the editor): the command list alone. */
static void run_line_alone(SxConsole *con, const char *word)
{
    char msg[SX_EDIT_MAX + 128];
    const int idx = sx_command_lookup(word, g_sx_command_names, g_sx_command_count);
    if (idx == SX_LOOKUP_AMBIGUOUS)
    {
        put_text(con, "AMBIGUOUS COMMAND\r\n");
        return;
    }
    if (idx == SX_LOOKUP_NONE)
    {
        (void)snprintf(msg, sizeof msg, "%s: no such command or program\r\n", word);
    }
    else
    {
        (void)snprintf(msg, sizeof msg, "%s: not done: no SINTRAN session for this terminal\r\n",
                       g_sx_command_names[idx]);
    }
    put_text(con, msg);
}

/* EXPLAIN / DESCRIBE <command> (own_commands.h): the command's description from the SINTRAN help
 * (sx_help.h), cut to the console's width less one, each line ended by CR LF. The name is taken
 * as ndmonlib takes a command name at the @ prompt (sx_help_find). */
static void explain(SxConsole *con, SxRunner *runner, SxSession *session, const char *own,
                    const char *params)
{
    char msg[SX_EDIT_MAX + 600];
    const char *p = (params != NULL) ? params : "";
    while (*p == ' ' || *p == ',')
    {
        p++;
    }
    char name[96];
    size_t n = 0;
    while (p[n] != '\0' && p[n] != ' ' && p[n] != ',' && n + 1 < sizeof name)
    {
        name[n] = p[n];
        n++;
    }
    name[n] = '\0';
    const SxHelp *h = sx_help_shared();
    if (n == 0)
    {
        (void)snprintf(msg, sizeof msg, "%s: name a command, for example %s LIST-FILES\r\n", own,
                       own);
        say(con, runner, session, msg);
        return;
    }
    if (h == NULL)
    {
        (void)snprintf(msg, sizeof msg, "%s: not done: no memory for the help\r\n", own);
        say(con, runner, session, msg);
        return;
    }
    const int at = sx_help_find(h, name);
    if (at == SX_LOOKUP_NONE)
    {
        (void)snprintf(msg, sizeof msg, "%s: no command is called %.80s\r\n", own, name);
        say(con, runner, session, msg);
        return;
    }
    if (at == SX_LOOKUP_AMBIGUOUS)
    {
        /* The names that fit, after the question line, as many on a line as fit in COLS - 1. */
        const size_t room = 16384; /* every command name, ", " between them */
        char *fits = malloc(room);
        if (fits == NULL)
        {
            return;
        }
        (void)snprintf(msg, sizeof msg, "%s: %.80s fits more than one command:\r\n", own, name);
        say(con, runner, session, msg);
        (void)sx_help_fits(h, name, fits, room);
        const char *f = fits;
        while (*f != '\0')
        {
            size_t len = strlen(f);
            if (len > COLS - 1)
            {
                len = COLS - 1;
                while (len > 0 && f[len] != ' ')
                {
                    len--;
                }
                len = (len == 0) ? COLS - 1 : len;
            }
            (void)snprintf(msg, sizeof msg, "%.*s\r\n", (int)len, f);
            say(con, runner, session, msg);
            f += len;
            while (*f == ' ')
            {
                f++;
            }
        }
        free(fits);
        return;
    }
    const size_t need = sx_help_describe(h, (size_t)at, COLS - 1, NULL, 0);
    char *text = malloc(need + 1);
    char *crlf = (text != NULL) ? malloc((2 * need) + 1) : NULL;
    if (crlf == NULL)
    {
        free(text);
        (void)snprintf(msg, sizeof msg, "%s: not done: no memory for the text\r\n", own);
        say(con, runner, session, msg);
        return;
    }
    (void)sx_help_describe(h, (size_t)at, COLS - 1, text, need + 1);
    size_t k = 0;
    for (size_t i = 0; text[i] != '\0'; i++)
    {
        if (text[i] == '\n')
        {
            crlf[k++] = '\r';
        }
        crlf[k++] = text[i];
    }
    crlf[k] = '\0';
    say(con, runner, session, crlf);
    free(crlf);
    free(text);
}

static bool run_job(SxConsole *con, SxRunner *runner, SxSession *session);
static bool run_termination(SxConsole *con, SxRunner *runner, SxSession *session);
static void run_loader(SxConsole *con, SxRunner *runner, SxSession *session);

/* One line through ndmonlib's command list (mon_command_line.h): the lookup, the parameters, the
 * questions and the texts are ndmonlib's; a command it does not carry out is named, a form it has
 * not measured prints its why. Returns true when the line logged out. */
static bool run_line(SxConsole *con, SxRunner *runner, SxSession *session, const char *line)
{
    char word[SX_EDIT_MAX + 1];
    char msg[SX_EDIT_MAX + 600];
    command_word(line, word, sizeof word);
    if (word[0] == '\0')
    {
        /* Nothing runs; the command loop's CRLF before the next prompt still comes, so a bare
         * RETURN gives the echo's line end and then this one (S3CP OPCOM 050346 calls S3IMED
         * CRLF 026750 before every prompt; lane 2 src/tests/bak-corpus second.expected/24.out,
         * src/docs/BUGS.md S36). After a command that ran, that line end is part of the texts
         * ndmonlib prints (their framing was measured on lane 2 as a whole). */
        say(con, runner, session, "\r\n");
        return false;
    }
    if (runner == NULL || session == NULL)
    {
        run_line_alone(con, word);
        return false;
    }
    while (*line == ' ' || *line == '@')
    {
        line++;
    }
    /* MON-LOG <program> [arguments]: that run writes a monitor-call log (run.h,
     * sx_session_mon_log_next). A sintranx word, not a SINTRAN III command: the full word
     * only, and no SINTRAN III command begins with MON (ndmonlib sintran_commands.txt). */
    if (strncasecmp(line, MON_LOG_WORD, sizeof MON_LOG_WORD - 1) == 0
        && (line[sizeof MON_LOG_WORD - 1] == '\0' || line[sizeof MON_LOG_WORD - 1] == ' '
            || line[sizeof MON_LOG_WORD - 1] == ','))
    {
        line += sizeof MON_LOG_WORD - 1;
        while (*line == ' ' || *line == ',')
        {
            line++;
        }
        command_word(line, word, sizeof word);
        if (word[0] == '\0')
        {
            say(con, runner, session, "MON-LOG: name the program to run after it\r\n");
            return false;
        }
        sx_session_mon_log_next(session);
    }
    MonCommandStep step;
    int rc = sx_session_line_begin(runner, session, line, &step);
    rc = ask_questions(con, runner, session, rc, &step);
    /* A command can wait more than once: TERMINAL-STATUS ,5 lists, waits 5 s, lists again until
     * ESCAPE (ndmonlib mon_command_wait_end gives MON_COMMAND_WAIT again with a new wait). A shell that
     * waited once printed two lists, then "not done: ndmonlib answered 9" (test escape_prompt_app). */
    while (rc == MON_COMMAND_WAIT)
    {
        rc = hold_wait(con, runner, session, &step);
    }
    if (rc == MON_COMMAND_REMOTE)
    {
        rc = remote_wait(con, runner, session, &step);
    }
    const char *name = (step.command != NULL) ? step.command : word;
    switch (rc)
    {
    case MON_COMMAND_DONE:
        return step.command != NULL && strcmp(step.command, LOGOUT_COMMAND) == 0;
    case MON_COMMAND_NO_SUCH: {
        /* A MODE given through 70B by the program (ndmonlib mon_command_line_nd100) opens the
         * job and plugs it into the program's file 1; lane 2 carried the job's lines out after the
         * program ended, their echo in the output file, only the @ on the terminal (nd-lang probe
         * MPDA, docs/measurements/lane-b-round11-2026-12-14.md section 1). */
        const bool job_before = sx_session_mode_running(runner, session);
        if (!run_program(con, runner, session, word, line))
        {
            (void)snprintf(msg, sizeof msg, "%s: no such command or program\r\n", word);
            say(con, runner, session, msg);
        }
        if (logged_out_by_program(session))
        {
            return true; /* as LOGOUT at the prompt: the shell ends with 2 */
        }
        if (!job_before && sx_session_mode_running(runner, session))
        {
            return run_job(con, runner, session);
        }
        if (!job_before)
        {
            return run_termination(con, runner, session); /* after a user break, when enabled */
        }
        return false;
    }
    case MON_COMMAND_NO_ROW: {
        /* START-TADADM, STOP-TADADM and TADADM are carried out by sintranx (tad/tad.h). */
        const int tad = sx_tad_command(sx_runner_tad(runner), name,
                                       (step.params != NULL) ? step.params : "", msg, sizeof msg);
        if (tad == 0)
        {
            say(con, runner, session, msg);
            return false;
        }
        if (tad < 0)
        {
            char why[SX_EDIT_MAX + 600];
            (void)snprintf(why, sizeof why, "%.80s: not done: %.400s\r\n", name, msg);
            say(con, runner, session, why);
            return false;
        }
        (void)snprintf(msg, sizeof msg, "%s: not in sintranx yet\r\n", name);
        break;
    }
    case MON_COMMAND_NOT_SUPPORTED:
        (void)snprintf(msg, sizeof msg, "%s: not done: %s\r\n", name, step.why);
        break;
    case MON_COMMAND_HOST:
        explain(con, runner, session,
                (step.own_index < g_sx_own_command_count) ? g_sx_own_commands[step.own_index] : word,
                step.params);
        return false;
    case MON_COMMAND_MODE:
        return run_job(con, runner, session);
    case MON_COMMAND_RT_LOADER:
        run_loader(con, runner, session);
        return false;
    case MON_COMMAND_EMPTY:
    case ANSWER_GONE:
        return false;
    case MON_COMMAND_BINARY:
        /* LOAD-BINARY, PLACE-BINARY, GOTO-USER: ndmonlib has read the file, printed SINTRAN III's
         * texts and says which words go where and where to start (mon_command_binary). The words
         * are in the terminal's ND-100 memory already (run.c binary_take, in the same kernel
         * call); kept between commands, as on lane 2 (nd-lang
         * docs/measurements/load-place-goto-2026-12-10.md section 4). A start runs that memory
         * as it is, from the address, like any program of the terminal. */
        {
            bool start = false;
            uint16_t address = 0;
            char why[300];
            if (sx_session_binary(session, &start, &address, why, sizeof why) != 0)
            {
                (void)snprintf(msg, sizeof msg, "%s: not done: %s\r\n", name, why);
                break;
            }
            if (!start)
            {
                return false; /* PLACE-BINARY, or a CHECKSUM ERROR: placed, not started */
            }
            static _Thread_local char run_msg[PROGRAM_MSG_MAX];
            const int ran = sx_run_binary(runner, session, name, address, run_msg, sizeof run_msg);
            program_said(con, runner, session, ran, true, run_msg);
            return false;
        }
    default:
        (void)snprintf(msg, sizeof msg, "%s: not done: ndmonlib answered %d\r\n", name, rc);
        break;
    }
    say(con, runner, session, msg);
    return false;
}

/* MODE: ndmonlib has opened the job (MON_COMMAND_MODE). Each line it gives is carried out as if
 * typed at the @ prompt, with the job's console as the session's (sx_session_mode_next puts it in
 * again before every line); ndmonlib writes the echo, the texts of the job and the output. A form
 * ndmonlib has not measured ends the job with its why. Then the job ends and the session's console
 * is the job around it, or the window (sx_session_mode_end). Returns true when a line of the job
 * logged out. The file is read whole when the job begins (mon_mode.h), so the job ends by itself;
 * a program in it ends when the window closes, as at the prompt. */
/* The background termination commands that wait (ndmonlib mon_mode_termination_next): after a MODE job read its
 * file to the end with termination handling enabled, and after a user break with user break enabled, lane 2 carried
 * each out on the terminal as if typed, without printing it (nd-lang
 * docs/measurements/termination-handling-lane2-2026-12-20.md sections 5 and 7; the UE installer, S119). Returns true
 * when one logged out. */
static bool run_termination(SxConsole *con, SxRunner *runner, SxSession *session)
{
    char line[SX_EDIT_MAX + 1];
    char why[300];
    char msg[sizeof why + 64];
    int next = 0;
    while ((next = sx_session_termination_next(runner, session, line, sizeof line, why,
                                               sizeof why)) == 1)
    {
        if (run_line(con, runner, session, line))
        {
            return true;
        }
    }
    if (next < 0)
    {
        (void)snprintf(msg, sizeof msg, "termination commands: not carried out (%s)\r\n", why);
        say(con, runner, session, msg);
    }
    return false;
}

static bool run_job(SxConsole *con, SxRunner *runner, SxSession *session)
{
    char line[SX_EDIT_MAX + 1];
    char why[300];
    char msg[sizeof why + 64];
    bool out = false;
    int next = MON_MODE_END;
    while (!out && (next = sx_session_mode_next(runner, session, line, sizeof line, why,
                                                sizeof why)) == MON_MODE_RUN)
    {
        out = run_line(con, runner, session, line);
    }
    if (next == MON_MODE_STOP)
    {
        (void)snprintf(msg, sizeof msg, "MODE: not carried out (%s)\r\n", why);
        say(con, runner, session, msg);
    }
    sx_session_mode_end(runner, session);
    if (!out && !sx_session_mode_running(runner, session))
    {
        out = run_termination(con, runner, session); /* after the outermost job */
    }
    return out;
}

int sx_shell_job_lines(SxConsole *con, SxRunner *runner, SxSession *session, char *why,
                       size_t why_max)
{
    /* A batch job's lines: the loop of run_job, but the job is ended by the caller
     * (ndmonlib mon_batch_job_end ends the job and writes the batch end after it). A LOGOUT in
     * a batch job is ILLEGAL COMMAND in ndmonlib, so no line logs the session out. */
    char line[SX_EDIT_MAX + 1];
    int next = MON_MODE_END;
    if (why != NULL && why_max > 0)
    {
        why[0] = '\0';
    }
    while ((next = sx_session_mode_next(runner, session, line, sizeof line, why, why_max)) ==
           MON_MODE_RUN)
    {
        (void)run_line(con, runner, session, line);
    }
    return next;
}

/* RT-LOADER: ndmonlib has begun the loader (MON_COMMAND_RT_LOADER) and written its start text and
 * prompt "*". Each line typed is echoed with its CR LF and given to the loader, which writes its
 * answer and the next prompt (mon_rt_loader.h), until EXIT-LOADER or a form it has not measured.
 * Each line counts as a line of the terminal, as at the @ prompt (sx_session_line_taken / done),
 * so the MCP tool run and the tests see every one. Inside a MODE job the loader takes the job's
 * next lines, each echoed as it stands with CR LF after the loader's "*" (lane 2 run RTL3, nd-lang
 * docs/measurements/rt-commands-lane2-2026-12-06.md section 4); after EXIT-LOADER the job goes on.
 * A job that ends inside the loader was not measured and stops by name. */
static void run_loader(SxConsole *con, SxRunner *runner, SxSession *session)
{
    char line[SX_EDIT_MAX + 1];
    char why[300];
    char msg[sizeof why + 64];
    const bool in_job = sx_session_mode_running(runner, session);
    for (;;)
    {
        if (in_job)
        {
            const int got = sx_session_mode_program_line(runner, session, line, sizeof line, why,
                                                         sizeof why);
            if (got != 1)
            {
                sx_session_loader_end(runner, session);
                (void)snprintf(msg, sizeof msg, "RT-LOADER: not carried out (%s)\r\n",
                               got == 0 ? "the MODE job ended inside the RT LOADER (not measured)" : why);
                say(con, runner, session, msg);
                return;
            }
            const int next = sx_session_loader_line(runner, session, line, why, sizeof why);
            if (next == MON_RT_LOADER_EXIT)
            {
                return;
            }
            if (next != MON_RT_LOADER_MORE)
            {
                (void)snprintf(msg, sizeof msg, "%s\r\n", why);
                say(con, runner, session, msg);
                return;
            }
            continue;
        }
        sx_session_line_done(session); /* the line before (RT-LOADER, or the last loader line) */
        /* ESCAPE at the loader's "*" ends the loader: CR LF and back to @ (lane 2, Lane B's runs
         * qesc1..3, the same each time). */
        const int got = read_answer(con, runner, session, NULL, line, sizeof line);
        if (got == ANSWER_ESCAPE)
        {
            sx_session_loader_end(runner, session);
            put_text(con, "\r\n");
            return;
        }
        if (got != 0)
        {
            sx_session_loader_end(runner, session); /* the window closed */
            return;
        }
        sx_session_line_taken(session);
        const int next = sx_session_loader_line(runner, session, line, why, sizeof why);
        if (next == MON_RT_LOADER_EXIT)
        {
            return;
        }
        if (next != MON_RT_LOADER_MORE)
        {
            (void)snprintf(msg, sizeof msg, "%s\r\n", why);
            say(con, runner, session, msg);
            return;
        }
    }
}

/* The line editor setting (owner, 2026-12-09): a named record with a comment in the host folder
 * SINTRANX/settings, beside XMSG.json, made with the default when missing (the pattern of
 * core.c's XMSG setting). "line_editor_shared_keys" is "sintran" (the default) or "pc". */
#define LINE_EDITOR_SETTING_DIR  "SINTRANX/settings"
#define LINE_EDITOR_SETTING_FILE "SINTRANX/settings/LINE-EDITOR.json"
#define LINE_EDITOR_SETTING_TEXT                                                                \
    "{\n"                                                                                       \
    "  \"line_editor_shared_keys\": \"sintran\",\n"                                             \
    "  \"comment\": \"Who gets TAB at the @ prompt. sintran: SINTRAN III's meaning (TAB fills "    \
    "with spaces to the tab stops 8, 14, 30, 40, 50, 60, 70, 80). pc: TAB completes command "  \
    "names. BACKSPACE and DEL delete left of the cursor with both. "                           \
    "Read when a terminal window's shell starts.\"\n"                                          \
    "}\n"

static SxSharedKeys shared_keys_setting(const char *root)
{
    const char *r = (root != NULL) ? root : ".";
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" LINE_EDITOR_SETTING_FILE, r) >= (int)sizeof path)
    {
        return SX_SHARED_SINTRAN;
    }
    char text[2048];
    FILE *f = fopen(path, "r");
    if (f == NULL)
    {
        char dir[PATH_MAX];
        (void)snprintf(dir, sizeof dir, "%s/SINTRANX", r);
        (void)sx_mkdir(dir, 0755);
        (void)snprintf(dir, sizeof dir, "%s/" LINE_EDITOR_SETTING_DIR, r);
        if (sx_mkdir(dir, 0755) != 0 && errno != EEXIST)
        {
            return SX_SHARED_SINTRAN;
        }
        FILE *w = fopen(path, "w");
        if (w != NULL)
        {
            (void)fputs(LINE_EDITOR_SETTING_TEXT, w);
            (void)fclose(w);
        }
        return SX_SHARED_SINTRAN;
    }
    const size_t got = fread(text, 1, sizeof text - 1, f);
    const bool bad = ferror(f) || !feof(f);
    (void)fclose(f);
    text[bad ? 0 : got] = '\0';
    cJSON *j = cJSON_Parse(text);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "line_editor_shared_keys");
    SxSharedKeys keys = SX_SHARED_SINTRAN;
    if (cJSON_IsString(v) && strcmp(v->valuestring, "pc") == 0)
    {
        keys = SX_SHARED_PC;
    }
    else if (!cJSON_IsString(v) || strcmp(v->valuestring, "sintran") != 0)
    {
        (void)fprintf(stderr,
                      "sintranx: %s: \"line_editor_shared_keys\" is not \"sintran\" or \"pc\"; "
                      "SINTRAN's meaning is used\n",
                      path);
    }
    cJSON_Delete(j);
    return keys;
}

/* The logged-in user's own choice (PLAN J5): the keys line of (USER)DESKTOP:SXCF, set in the
 * Desktop settings window, wins over the system's LINE-EDITOR.json; without the line, or with a
 * file that is refused (the refusal is printed on stderr), the system's setting stays. */
static SxSharedKeys user_shared_keys(SxRunner *runner, const SxSession *session,
                                     SxSharedKeys system)
{
    const char *user = (session != NULL) ? sx_session_user(session) : NULL;
    if (user == NULL || user[0] == '\0')
    {
        return system;
    }
    SxDesktopUser desk;
    sx_desktop_user_defaults(&desk);
    char why[256] = "";
    if (sx_desktop_user_load(sx_runner_kernel(runner), user, &desk, why, sizeof why) != 0)
    {
        (void)fprintf(stderr, "sintranx: %s; the system's line editor keys are used\n", why);
        return system;
    }
    if (desk.keys == SX_DESKTOP_KEYS_PC)
    {
        return SX_SHARED_PC;
    }
    return (desk.keys == SX_DESKTOP_KEYS_SINTRAN) ? SX_SHARED_SINTRAN : system;
}

int sx_shell_run(SxConsole *con, SxRunner *runner, SxSession *session)
{
    if (con == NULL)
    {
        return -1;
    }
    static _Thread_local SxEditor ed; /* large (the history): not on the thread's stack */
    static _Thread_local CompleteCtx complete_ctx;
    complete_ctx.runner = runner;
    complete_ctx.session = session;
    sx_editor_init(&ed, complete_commands, &complete_ctx);
    sx_editor_init(&s_answer, NULL, NULL);
    s_answer.e->keep_lower = true; /* a question's answer goes on as typed */
    if (runner != NULL)
    {
        ed.shared = shared_keys_setting(sx_runner_root(runner));
        ed.shared = user_shared_keys(runner, session, ed.shared);
    }
    /* The session's one SINTRAN line editor (ndmonlib MonSession.line_edit): MONED edits a
     * program's device-0 line against the same old line, as SINTRAN III does (nd-lang
     * docs/measurements/moned-keys-lane2-2026-12-09.md). */
    if (session != NULL)
    {
        sx_editor_attach(&ed, sx_session_line_edit(session));
    }
    /* A line carried out whose end is not yet published (sx_session_line_done): it is published
     * once the next @ prompt is on the screen, so whoever waits for the line's end (the MCP tool
     * run, BUGS S51) sees the prompt too. Published before the prompt, "\r@" came after the
     * answer had been read and landed in front of the next line's output (commands_console). */
    bool line_open = false;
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
        int32_t type = 0;
        if (sx_session_terminal_type(runner, session, &type) == 0)
        {
            sx_editor_set_display_type(&ed, (int)type); /* VDUTT: the own terminal's type word */
        }
        size_t drawn = 0;
        redraw(con, PROMPT, &ed, &drawn);
        if (error_report[0] != '\0')
        {
            /* Lane 2: the report comes after the @ and no @ follows it; the next line is typed on
             * the empty row below (nd-lang
             * docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md). */
            put_text(con, error_report);
            error_report[0] = '\0';
        }
        if (line_open)
        {
            sx_session_line_done(session); /* NULL session: nothing */
            line_open = false;
        }
        SxEditResult res = SX_EDIT_MORE;
        while (res != SX_EDIT_DONE)
        {
            int key = sx_console_read_key(con);
            if (key < 0)
            {
                return 0; /* the window closed */
            }
            /* ESCAPE at the @ prompt: the line typed so far is thrown away, then CR LF and the @
             * again. Lane 2 (nd-lang docs/measurements/lane-c-round10-2026-12-14.md section 2): ESCAPE
             * at an empty @ printed CR LF @; after LIST-FI and after WHO the same, and the next line
             * ran alone. With the escape function off the key goes to the line editor as before. */
            if (key == 033 && runner != NULL && session != NULL &&
                sx_session_escape_break(runner, session, key) == 1)
            {
                put_text(con, "\r\n");
                sx_editor_begin(&ed);
                drawn = 0;
                redraw(con, PROMPT, &ed, &drawn);
                continue;
            }
            char before[SX_EDIT_TEXT]; /* the line may hold 104 before a cut */
            const size_t before_len = ed.e->len;
            const size_t before_pos = ed.e->pos;
            memcpy(before, ed.e->text, before_len + 1);
            res = sx_editor_key(&ed, key);
            if (res == SX_EDIT_STOP)
            {
                break;
            }
            echo_key(con, PROMPT, &ed, res, before, before_len, before_pos, &drawn);
        }
        if (res == SX_EDIT_STOP)
        {
            /* A key whose case was not measured on lane 2 (ndmonlib MonLineEdit.not_measured):
             * the line is not run and the stop says why, by name. */
            put_text(con, "\r\n");
            put_text(con, ed.e->not_measured);
            put_text(con, "\r\n");
            ed.e->text[0] = '\0';
            ed.e->len = 0;
            ed.e->pos = 0;
            continue;
        }
        sx_session_line_taken(session); /* NULL session: nothing */
        /* the command processor waited for this line and its RETURN broke: the time slicer's break
         * bit (TSTBA; lane 2 gave BAK01 55B after a line typed at 40B) */
        sx_session_line_typed(runner, session);
        if (!ed.e->echoed)
        {
            put_text(con, "\r\n"); /* EDIT ends every line itself: RETURN's CR LF is ETCI's
                                    * (027200), CTRL-D's and CTRL-L's their own, CTRL-F none */
        }
        char word[SX_EDIT_MAX + 1];
        command_word(ed.e->text, word, sizeof word);
        /* EXIT is no command of its own here: SINTRAN III looks it up as a program name, as
         * any other word (lane 2 at @: "EXIT", CR LF, NO SUCH FILE NAME; owner 2026-12-13). */
        sx_session_wait_room(session);
        const bool out = run_line(con, runner, session, ed.e->text);
        if (out)
        {
            sx_session_line_done(session);
            return 2;
        }
        line_open = true; /* published after the next prompt (line_open above) */
    }
}
