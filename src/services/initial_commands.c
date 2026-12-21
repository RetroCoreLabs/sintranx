/*
 * initial_commands.c - the initial commands at boot (initial_commands.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "initial_commands.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "mon_batch.h"
#include "mon_command_line.h"
#include "services.h" /* SX_SERVICES_ADMIN: SYSTEM */

/* The file's text: MON_INITIAL_MAX lines of MON_INITIAL_LEN at most, with their line ends. */
#define FILE_MAX (MON_INITIAL_MAX * (MON_INITIAL_LEN + 2) + 1)

typedef struct
{
    char lines[MON_INITIAL_MAX][MON_INITIAL_LEN];
    size_t n;
    char why[200];
} ListJob;

/* On the kernel thread: ndmonlib's list replaced by the file's lines. */
/* On the kernel thread: mon_initial_commands_set_running(*arg). */
static int set_running_call(void *arg)
{
    mon_initial_commands_set_running(*(const bool *)arg);
    return 0;
}

static int fill_call(void *arg)
{
    ListJob *j = arg;
    mon_initial_commands_clear();
    for (size_t i = 0; i < j->n; i++)
    {
        if (mon_initial_commands_add(j->lines[i], j->why, sizeof j->why) != 0)
        {
            mon_initial_commands_clear();
            return -1;
        }
    }
    return 0;
}

/* The file cut into lines (CR and LF both end a line; empty lines skipped). 0, 1 when the file
 * is missing, -1 with j->why when it cannot be read or does not fit. */
static int read_file(const char *root, ListJob *j)
{
    char path[1100];
    static char text[FILE_MAX];
    const int w = snprintf(path, sizeof path, "%s/%s", root, SX_INITIAL_COMMANDS_FILE);
    if (w < 0 || (size_t)w >= sizeof path)
    {
        (void)snprintf(j->why, sizeof j->why, "the root's path is too long");
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        if (errno == ENOENT)
        {
            return 1;
        }
        (void)snprintf(j->why, sizeof j->why, "%s cannot be opened", SX_INITIAL_COMMANDS_FILE);
        return -1;
    }
    const size_t got = fread(text, 1, sizeof text - 1, fp);
    const int more = fgetc(fp);
    const int bad = ferror(fp);
    (void)fclose(fp);
    if (bad != 0 || more != EOF)
    {
        (void)snprintf(j->why, sizeof j->why, "%s cannot be read or is longer than %zu bytes",
                       SX_INITIAL_COMMANDS_FILE, sizeof text - 1);
        return -1;
    }
    text[got] = '\0';
    j->n = 0;
    size_t i = 0;
    while (i < got)
    {
        size_t len = strcspn(text + i, "\r\n");
        if (len > 0)
        {
            if (j->n >= MON_INITIAL_MAX || len >= MON_INITIAL_LEN)
            {
                (void)snprintf(j->why, sizeof j->why,
                               "%s holds more than %d lines or a line of %d characters or more",
                               SX_INITIAL_COMMANDS_FILE, MON_INITIAL_MAX, MON_INITIAL_LEN);
                return -1;
            }
            memcpy(j->lines[j->n], text + i, len);
            j->lines[j->n][len] = '\0';
            j->n++;
        }
        i += len;
        i += strspn(text + i, "\r\n");
    }
    return 0;
}

/* One line carried out; true when it was. A line not carried out is said in the log by name.
 * SDL_Log numbers go as SDL_PRIu64: SDL checks its formats as printf, which on MinGW GCC is
 * msvcrt printf and has no %zu. */
static bool run_line(SxRunner *r, SxSession *s, size_t number, const char *line)
{
    MonCommandStep step;
    memset(&step, 0, sizeof step);
    const int rc = sx_session_line_begin(r, s, line, &step);
    const char *name = (step.command != NULL) ? step.command : line;
    switch (rc)
    {
    case MON_COMMAND_DONE:
        return true;
    case MON_COMMAND_ASK:
        (void)sx_session_line_answer(r, s, NULL, &step); /* the question dropped */
        SDL_Log("initial command %" SDL_PRIu64 " not carried out: %s asks \"%s\"; no one "
                "answers an initial command in sintranx (BUGS S41)",
                (Uint64)number, name, (step.prompt != NULL) ? step.prompt : "");
        return false;
    case MON_COMMAND_NOT_SUPPORTED:
        SDL_Log("initial command %" SDL_PRIu64 " not carried out: %s: %s (BUGS S41)",
                (Uint64)number, name, step.why);
        return false;
    case MON_COMMAND_NO_ROW:
        SDL_Log("initial command %" SDL_PRIu64 " not carried out: %s is not in sintranx yet "
                "(BUGS S41)",
                (Uint64)number, name);
        return false;
    case MON_COMMAND_NO_SUCH:
    {
        /* As at @, a name that is no command is looked up as a program file; a refusal prints
         * SINTRAN III's text ("NAME" CR LF NO SUCH FILE NAME CR LF ..., lane 2 boot 1). */
        char path[512];
        const char *args = NULL;
        char why[300] = "";
        const int found = sx_session_program(r, s, line, path, sizeof path, &args, why, sizeof why);
        if (found == 0)
        {
            return false; /* refused; the text is printed */
        }
        SDL_Log("initial command %" SDL_PRIu64 " not carried out: %s: %s (BUGS S41)",
                (Uint64)number, name,
                (found < 0) ? why : "a program as an initial command is not built");
        return false;
    }
    default:
        SDL_Log("initial command %" SDL_PRIu64 " not carried out: %s: ndmonlib answered %d, "
                "not built as an initial command (BUGS S41)",
                (Uint64)number, name, rc);
        return false;
    }
}

size_t sx_initial_commands_boot_text(const char *text, size_t n)
{
    if (text == NULL)
    {
        return 0;
    }
    /* The form typed at @ ends in an empty line before the prompt: at boot that line is not
     * printed. A text that is only that line (SET-ERROR-DEVICE 1) gives nothing. */
    if (n == 2 && text[0] == '\r' && text[1] == '\n')
    {
        return 0;
    }
    if (n >= 4 && memcmp(text + n - 4, "\r\n\r\n", 4) == 0)
    {
        return n - 2;
    }
    return n;
}

int sx_initial_commands_run(SxRunner *r, SxConsole *console, size_t *done, size_t *total)
{
    static ListJob job; /* about 4 KB: not on the stack */
    memset(&job, 0, sizeof job);
    if (done != NULL)
    {
        *done = 0;
    }
    if (total != NULL)
    {
        *total = 0;
    }
    if (r == NULL || sx_runner_root(r) == NULL)
    {
        return -1;
    }
    const int read = read_file(sx_runner_root(r), &job);
    if (read < 0)
    {
        SDL_Log("initial commands: none carried out: %s", job.why);
        return -1;
    }
    if (read > 0)
    {
        return 0; /* no file: no initial commands */
    }
    /* The session writes to a console of its own; each line's text goes on to the caller's
     * console (terminal 1 in the app) as it is at boot (sx_initial_commands_boot_text). */
    SxConsole *own = sx_console_create();
    SxSession *s = (own != NULL) ? sx_session_create_plain(r, own, SX_SERVICES_ADMIN, 0) : NULL;
    int rc = -1;
    if (s == NULL || sx_session_kernel_call(r, s, fill_call, &job, &rc) != 0 || rc != 0)
    {
        SDL_Log("initial commands: none carried out: %s",
                (s == NULL)      ? "no SYSTEM session"
                : job.why[0] != 0 ? job.why
                                 : "the kernel thread did not take the call");
        if (s != NULL)
        {
            sx_session_destroy(r, s);
        }
        if (own != NULL)
        {
            sx_console_close(own);
            sx_console_destroy(own);
        }
        return -1;
    }
    /* From the first initial command to the last, ndmonlib knows they are running: a BATCH among them starts a
     * process whose TERMINAL-STATUS row shows OUT OF, as the boot's does on lane 2 (TSB4); a typed BATCH's does
     * not (TSB5 to TSB8). Set and cleared on the kernel thread, as every ndmonlib call is. */
    bool on = true;
    (void)sx_session_kernel_call(r, s, set_running_call, &on, NULL);
    size_t ok = 0;
    uint64_t seen = 0;
    static char text[SX_CONSOLE_OUTPUT_KEEP]; /* one line's text; not on the stack */
    for (size_t i = 0; i < job.n; i++)
    {
        ok += run_line(r, s, i + 1, job.lines[i]) ? 1u : 0u;
        uint64_t now = seen;
        const size_t n = sx_console_output_since(own, seen, text, sizeof text, &now);
        seen = now;
        if (console != NULL)
        {
            (void)sx_console_write(console, text, sx_initial_commands_boot_text(text, n));
        }
    }
    on = false;
    (void)sx_session_kernel_call(r, s, set_running_call, &on, NULL);
    SDL_Log("initial commands: %" SDL_PRIu64 " of %" SDL_PRIu64 " carried out as SYSTEM",
            (Uint64)ok, (Uint64)job.n);
    sx_console_close(own);
    sx_session_destroy(r, s);
    sx_console_destroy(own);
    if (done != NULL)
    {
        *done = ok;
    }
    if (total != NULL)
    {
        *total = job.n;
    }
    return 0;
}
