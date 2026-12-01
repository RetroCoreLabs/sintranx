/*
 * run.c - running a program from the sintranx shell (see run.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * What runs where:
 *   - the terminal thread: the ND-100 CPU (nd100_run_execute), which stops at each MON;
 *   - the kernel thread: everything that touches ndmonlib - the session's creation, the
 *     program's load (nd100_run_load notes the program in the session being served), the
 *     command text for MON 12B, and every MON call (nd100_mon_glue_call). The session is made
 *     the one being served (mon_session_serve) around the load; the glue does it itself
 *     around each call.
 * The console callbacks below are called by ndmonlib, so on the kernel thread.
 */
#include "run.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "mon_file_table.h"
#include "mon_session.h"
#include "nd100_run.h"

/* A terminal's session. */
struct SxSession
{
    MonSession mon;      /* ndmonlib's record; used on the kernel thread only */
    ConsoleIO io;        /* the window as ndmonlib's console */
    SxConsole *con;
    size_t peek_seen;    /* keys waiting at the last peek_waiting (wait_for_new_input) */
    volatile int abort;  /* sx_session_abort */
};

struct SxRunner
{
    SxKernel *kernel;
    char root[512];
    bool nd100_up;
    SDL_Mutex *nd100_lock; /* one ND-100 CPU per process: one ND-100 program at a time */
};

/* ---- finding the program file ---- */

static int rank_entry(const char *entry, const char *name)
{
    if (strcasecmp(entry, name) == 0)
    {
        return 0;
    }
    const char *dot = strrchr(entry, '.');
    if (dot == NULL || (size_t)(dot - entry) != strlen(name) ||
        strncasecmp(entry, name, (size_t)(dot - entry)) != 0)
    {
        return 99;
    }
    if (strcasecmp(dot, ".bpun") == 0)
    {
        return 1;
    }
    if (strcasecmp(dot, ".prog") == 0)
    {
        return 2;
    }
    if (strcasecmp(dot, ".dom") == 0)
    {
        return 3;
    }
    return 99;
}

static bool is_side_file(const char *entry)
{
    const size_t n = strlen(entry);
    return n > 4 && strcasecmp(entry + n - 4, ".xat") == 0;
}

static bool is_regular(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

SxProgKind sx_program_find(const char *dir, const char *name, char *out, size_t size)
{
    if (dir == NULL || name == NULL || name[0] == '\0' || out == NULL || size == 0 ||
        strchr(name, '/') != NULL)
    {
        return SX_PROG_NONE;
    }
    DIR *d = opendir(dir);
    if (d == NULL)
    {
        return SX_PROG_NONE;
    }
    char best[256] = "";
    int best_rank = 99;
    const struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (is_side_file(e->d_name))
        {
            continue;
        }
        const int rank = rank_entry(e->d_name, name);
        if (rank < best_rank)
        {
            best_rank = rank;
            (void)snprintf(best, sizeof best, "%s", e->d_name);
        }
    }
    (void)closedir(d);
    if (best_rank == 99)
    {
        return SX_PROG_NONE;
    }
    const int n = snprintf(out, size, "%s/%s", dir, best);
    if (n < 0 || (size_t)n >= size || !is_regular(out))
    {
        return SX_PROG_NONE;
    }
    const char *dot = strrchr(best, '.');
    return (dot != NULL && strcasecmp(dot, ".dom") == 0) ? SX_PROG_ND500 : SX_PROG_ND100;
}

/* ---- the window as ndmonlib's console (called on the kernel thread) ---- */

static int io_read_char(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_read_key(s->con); /* bytes only while a program runs; -1: closed */
}

static void io_write_char(void *ctx, int ch)
{
    SxSession *s = ctx;
    const char c = (char)ch;
    (void)sx_console_write(s->con, &c, 1);
}

static bool io_char_available(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_peek_keys(s->con, NULL, 0) > 0;
}

static int io_wait_for_input(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_wait_keys(s->con, 0);
}

static int io_peek_char(void *ctx)
{
    SxSession *s = ctx;
    uint16_t k = 0;
    return (sx_console_peek_keys(s->con, &k, 1) > 0) ? (int)k : -1;
}

static void io_discard_typeahead(void *ctx)
{
    SxSession *s = ctx;
    while (sx_console_poll_key(s->con) >= 0)
    {
    }
}

static size_t io_peek_waiting(void *ctx, uint8_t *out, size_t max)
{
    SxSession *s = ctx;
    uint16_t keys[SX_CONSOLE_KEYS];
    const size_t room = (max < SX_CONSOLE_KEYS) ? max : SX_CONSOLE_KEYS;
    const size_t n = sx_console_peek_keys(s->con, keys, room);
    for (size_t i = 0; i < n && i < room; i++)
    {
        out[i] = (uint8_t)keys[i];
    }
    s->peek_seen = n;
    return n;
}

static int io_wait_for_new_input(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_wait_keys(s->con, s->peek_seen);
}

static bool io_is_typed(void *ctx)
{
    (void)ctx;
    return true; /* keys a person presses in the window */
}

/* ---- runner and sessions ---- */

SxRunner *sx_runner_create(SxKernel *k, const char *root, char *why, size_t whyn)
{
    if (k == NULL || why == NULL || whyn == 0)
    {
        return NULL;
    }
    why[0] = '\0';
    SxRunner *r = SDL_calloc(1, sizeof *r);
    if (r == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    r->kernel = k;
    (void)snprintf(r->root, sizeof r->root, "%s", (root != NULL) ? root : ".");
    r->nd100_lock = SDL_CreateMutex();
    if (r->nd100_lock == NULL)
    {
        (void)snprintf(why, whyn, "lock: %s", SDL_GetError());
        SDL_free(r);
        return NULL;
    }
    Nd100MachineSettings ms;
    nd100_run_machine_defaults(&ms); /* the machine of `nd100x --shell` */
    if (nd100_run_machine_start(&ms, why, whyn) != 0)
    {
        SDL_DestroyMutex(r->nd100_lock);
        SDL_free(r);
        return NULL;
    }
    r->nd100_up = true;
    return r;
}

void sx_runner_destroy(SxRunner *r)
{
    if (r == NULL)
    {
        return;
    }
    if (r->nd100_up)
    {
        nd100_run_machine_stop();
    }
    SDL_DestroyMutex(r->nd100_lock);
    SDL_free(r);
}

const char *sx_runner_root(const SxRunner *r)
{
    return (r != NULL) ? r->root : ".";
}

static int session_init_call(void *arg)
{
    SxSession *s = arg;
    mon_session_init(&s->mon);
    s->mon.console = &s->io;
    return 0;
}

SxSession *sx_session_create(SxRunner *r, SxConsole *con)
{
    if (r == NULL || con == NULL)
    {
        return NULL;
    }
    SxSession *s = SDL_calloc(1, sizeof *s);
    if (s == NULL)
    {
        return NULL;
    }
    s->con = con;
    s->io.read_char = io_read_char;
    s->io.write_char = io_write_char;
    s->io.char_available = io_char_available;
    s->io.context = s;
    s->io.wait_for_input = io_wait_for_input;
    s->io.peek_char = io_peek_char;
    s->io.discard_typeahead = io_discard_typeahead;
    s->io.peek_waiting = io_peek_waiting;
    s->io.wait_for_new_input = io_wait_for_new_input;
    s->io.is_typed = io_is_typed;
    int res = -1;
    if (sx_kernel_call(r->kernel, session_init_call, s, &res) != 0 || res != 0)
    {
        SDL_free(s);
        return NULL;
    }
    return s;
}

/* Close what the session still has open (its open_files hold host FILE handles). NULL
 * context: only the write-back of an ND-500 file mapped as a segment needs one, and a
 * program's own end (MON 0B) does that with its context. */
static int session_close_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(&s->mon);
    mon_file_table_close_all_for_exit(NULL);
    (void)mon_session_serve(before);
    return 0;
}

void sx_session_destroy(SxRunner *r, SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    if (r != NULL)
    {
        (void)sx_kernel_call(r->kernel, session_close_call, s, NULL);
    }
    SDL_free(s);
}

void sx_session_abort(SxSession *s)
{
    if (s != NULL)
    {
        s->abort = 1;
    }
}

/* ---- the ND-100 run ---- */

typedef struct
{
    SxSession *s;
    const char *path;
    const char *args;
    Nd100Loaded loaded;
    Nd100LoadResult result;
    char why[512];
} LoadJob;

static int load_call(void *arg)
{
    LoadJob *j = arg;
    MonSession *before = mon_session_serve(&j->s->mon);
    nd100x_ndmon_set_command_text(j->args);
    j->result = nd100_run_load(j->path, false, &j->loaded, j->why, sizeof j->why);
    (void)mon_session_serve(before);
    return 0;
}

typedef struct
{
    SxKernel *kernel;
    Nd100MonGlue glue;
    uint16_t mon;
} MonJob;

static int mon_call(void *arg)
{
    MonJob *m = arg;
    nd100_mon_glue_call(&m->glue, m->mon);
    return 0;
}

/* The CPU's MON handler, on the terminal thread: queue the call and wait for it. */
static void mon_handler(void *context, uint16_t mon_number)
{
    MonJob *m = context;
    m->mon = mon_number;
    if (sx_kernel_call(m->kernel, mon_call, m, NULL) != 0)
    {
        (void)snprintf(m->glue.stop_text, sizeof m->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)mon_number);
    }
}

static int run_nd100(SxRunner *r, SxSession *s, const char *path, const char *args, char *msg,
                     size_t msgn)
{
    LoadJob job;
    memset(&job, 0, sizeof job);
    job.s = s;
    job.path = path;
    job.args = args;
    if (sx_kernel_call(r->kernel, load_call, &job, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return -1;
    }
    if (job.result == ND100_LOAD_FAILED)
    {
        (void)snprintf(msg, msgn, "%s", job.why);
        return -1;
    }
    if (job.result == ND100_LOAD_HELD)
    {
        (void)snprintf(msg, msgn, "%s: a :BPUN that does not start by itself (action %o)",
                       path, (unsigned)job.loaded.action);
        return -1;
    }
    static MonJob mj; /* one ND-100 program at a time (nd100_lock) */
    memset(&mj, 0, sizeof mj);
    mj.kernel = r->kernel;
    mj.glue.session = &s->mon;
    mj.glue.collect_stop = 1;
    Nd100RunRequest req;
    memset(&req, 0, sizeof req);
    req.session = &s->mon;
    req.stop_flag = &s->abort;
    req.mon_handler = mon_handler;
    req.mon_context = &mj;
    static Nd100RunResult res;
    /* BUGS.md S7: with the host's own handler nd100_run_execute reports ENDED also when a MON
     * call stopped the program; nd100x is to say which end it was. */
    const Nd100RunEnd end = nd100_run_execute(&req, &res);
    switch (end)
    {
    case ND100_RUN_ENDED:
        return 0;
    case ND100_RUN_ABORTED:
        (void)snprintf(msg, msgn, "aborted");
        return -1;
    case ND100_RUN_MON_STOP:
        (void)snprintf(msg, msgn, "%s", mj.glue.stop_text);
        return -1;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)end);
        return -1;
    }
}

int sx_run_program(SxRunner *r, SxSession *s, SxProgKind kind, const char *path,
                   const char *args, char *msg, size_t msgn)
{
    if (r == NULL || s == NULL || path == NULL || msg == NULL || msgn == 0)
    {
        return -1;
    }
    msg[0] = '\0';
    if (kind == SX_PROG_ND500)
    {
        (void)snprintf(msg, msgn, "%s: ND-500 programs (:DOM) are not in sintranx yet", path);
        return -1;
    }
    if (kind != SX_PROG_ND100)
    {
        (void)snprintf(msg, msgn, "%s: not a program", path);
        return -1;
    }
    s->abort = 0;
    sx_console_set_bytes_only(s->con, true);
    SDL_LockMutex(r->nd100_lock);
    const int rc = run_nd100(r, s, path, (args != NULL) ? args : "", msg, msgn);
    SDL_UnlockMutex(r->nd100_lock);
    sx_console_set_bytes_only(s->con, false);
    return rc;
}
