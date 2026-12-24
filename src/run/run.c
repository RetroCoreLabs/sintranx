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
 * Terminal sessions, commands, and a session's program. What runs the program is its subsystem
 * (src/subsys). Everything here that touches ndmonlib runs on the kernel thread: the session's
 * creation, commands, the lookup. The console callbacks below are called by ndmonlib, so on the
 * kernel thread too, except the two waits for a key.
 */
#include "sx_host.h"
#include "run.h"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "mon.h"
#include "mon_command.h"
#include "mon_command_line.h"
#include "mon_config.h"
#include "mon_errors.h"
#include "mon_file_table.h"
#include "mon_login.h"
#include "mon_mode.h"
#include "mon_password.h"
#include "mon_rt_loader.h"
#include "mon_segments.h"
#include "mon_session.h"
#include "mon_terminal_state.h"
#include "mon_xmsg.h"
#include "mon175.h"
#include "ndmon/mon_clock.h"
#include "ndmon/mon_wait.h"
#include "nd100.h"
#include "native_programs.h"
#include "nd500.h"
#include "own_commands.h"
#include "snx.h"
#include "program.h"
#include "password.h"

/* A terminal's session. */
struct SxSession
{
    MonSession own;      /* ndmonlib's record of a session the runner made; kernel thread only */
    MonSession *mon;     /* the record used: &own, or a TAD's (sx_session_create_tad) */
    bool tad;            /* mon is a TAD's: the TAD made it, ends it and owns its console */
    const ConsoleIO *link_io; /* a TAD's: the link's console, under io while the program runs;
                               * NULL once the link is gone. Atomic access only (tad_link) */
    ConsoleIO io;        /* the window as ndmonlib's console */
    SxConsole *con;
    SxRunner *runner;    /* the runner that made it */
    bool on_terminal;    /* it has a terminal's number; set when it is made */
    uint16_t terminal_want; /* that number (sx_session_create_console); 0: the first free one */
    uint32_t login;      /* its log-in session (session.h) */
    char user[MON_USER_NAME_MAX]; /* the user it was logged in as */
    size_t peek_seen;    /* keys waiting at the last peek_waiting (wait_for_new_input) */
    SDL_AtomicInt abort;   /* sx_session_abort during the line */
    SDL_AtomicInt reading; /* its program's thread waits for a key */
    /* The own terminal's 52B bit 0 (bit 8) and escape character (bits 0-7) as ndmonlib last gave
     * them (ConsoleIO.capitals_changed, on the kernel thread); typed keys are turned with this copy
     * on the typing thread (key_typed). */
    SDL_AtomicInt capitals;
    SDL_AtomicInt nd100_p; /* the P register of its ND-100 program + 1 (sx_session_note_p); 0: none */
    void (*room)(void *ctx, const volatile int *stop); /* sx_session_set_line; NULL: a window */
    void *room_ctx;
    SxMon175Caller caller; /* the program running; owner 0: none. Under result_lock */

    /* The line results (sx_session_line_done / sx_session_result), under result_lock: the
     * shell's thread writes them, the MCP server's threads read them. */
    SDL_Mutex *result_lock;
    SxLineResult pending;   /* filled by sx_run_program during the line */
    SxLineResult published; /* the last finished line */

    /* The monitor-call log (ndmonlib mon_call_log.h). The flags and the path under
     * result_lock; the file is used on the kernel thread only. */
    bool mon_log_on;           /* every program run in this session (sx_session_set_mon_log) */
    bool mon_log_once;         /* the next program run only (MON-LOG typed before it) */
    char mon_log_path[1024];   /* the last log file written; "" none */
    FILE *mon_log_file;        /* open while a logged program runs */

    /* The reentrant subsystem the last sx_session_program found (it returned 2): written on the
     * kernel thread in program_call, read by the same terminal's thread after that call. */
    MonReentrant found;

    /* The last line's MON_COMMAND_BINARY (sx_session_binary): written on the kernel thread in
     * line_call, read by the same terminal's thread after that call. binary_run: the program being
     * started is that start (sx_run_binary), read by start_and_wait_plain on the same thread. */
    bool binary_done;          /* the last line gave MON_COMMAND_BINARY */
    bool binary_go;            /* start at binary_start */
    uint16_t binary_start;
    char binary_why[300];      /* the words were not placed: why */
    bool binary_run;

    /* The program a running ND-100 program started through 70B (start_program_hook): written
     * on the kernel thread during the run, under result_lock; run_one starts it on the same
     * terminal's thread once the caller has ended, with next_args as its command line. */
    bool next_pending;
    char next_path[1024];
    char next_args[MON_COMMAND_BUFFER];
};

struct SxRunner
{
    SxKernel *kernel;
    char root[512];
    SxProcTable *procs; /* the records of programs */
    SxSubsystems *subsystems;
    SDL_AtomicInt mon_log_all; /* sx_runner_set_mon_log: every program run gets a call log */
    uint32_t mon_log_runs;     /* call logs opened (part of the file name); kernel thread only */
    struct SxTad *tad;         /* sx_runner_set_tad: TADADM (tad/tad.h), NULL none */
    SxConsole *console1;       /* sx_runner_set_console: terminal 1's console, NULL none */
};

/* ---- the window as ndmonlib's console (called on the kernel thread) ---- */

/* A typed byte as a program reads it: even parity in bit 7, as the terminal card gives it on
 * lane 2 ('C' 103B is 303B, RETURN 215B; nd-lang measurements nd100-compilers-shell-2026-11-30
 * section 23). QED checks it and prints PARITY ERROR without it (BUGS S12). The read, the
 * peek and the look-ahead all give it, or they would disagree. The shell's own prompt reads
 * the console directly and gets the byte as typed. -1 and key codes above a byte pass as they
 * are. */
static int key_as_read(int key)
{
    return (key >= 0 && key <= 0377) ? mon_even_parity((uint8_t)key) : key;
}

static int io_read_char(void *ctx)
{
    SxSession *s = ctx;
    return key_as_read(sx_console_read_key(s->con)); /* bytes only while a program runs */
}

/* A byte a program writes to its terminal. A NUL is not sent: SINTRAN III VSX/500 L sent none to
 * the console card when SIMPLE-MAIN:PROG gave MON 2B with A 0 twenty times (lane 2, 2026-12-11,
 * nd100x ND100X_INPUT_TRACE: every byte written to the card; PLAN H20). Only A 0 was measured
 * (200B, NUL with the parity bit, was not). */
static void io_write_char(void *ctx, int ch)
{
    SxSession *s = ctx;
    if ((ch & 0xFF) == 0)
    {
        return;
    }
    const char c = (char)ch;
    (void)sx_console_write(s->con, &c, 1);
}

static bool io_char_available(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_peek_keys(s->con, NULL, 0) > 0;
}

/* The two waits below are made on the program's thread (ndmonlib mon_wait.h). */
static int wait_keys(SxSession *s, size_t seen)
{
    SDL_SetAtomicInt(&s->reading, 1);
    const int rc = sx_console_wait_keys(s->con, seen);
    SDL_SetAtomicInt(&s->reading, 0);
    return rc;
}

static int io_wait_for_input(void *ctx)
{
    return wait_keys(ctx, 0);
}

static int io_peek_char(void *ctx)
{
    SxSession *s = ctx;
    uint16_t k = 0;
    return (sx_console_peek_keys(s->con, &k, 1) > 0) ? key_as_read((int)k) : -1;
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
        out[i] = (uint8_t)key_as_read((int)keys[i]);
    }
    s->peek_seen = n;
    return n;
}

static int io_wait_for_new_input(void *ctx)
{
    SxSession *s = ctx;
    return wait_keys(s, s->peek_seen);
}

/* A wait for time (MON 104B) that a typed key ends at once, on the program's thread: an ESCAPE
 * typed during the wait then ends the program with USER BREAK straight away, as on SINTRAN III
 * (sintranx BUGS S74; ndmonlib ConsoleIO.wait_for_input_until). */
static int io_wait_for_input_until(void *ctx, size_t seen, int64_t timeout_ms)
{
    SxSession *s = ctx;
    const uint32_t ms = (timeout_ms <= 0) ? 0u : (timeout_ms > 0x7FFFFFFF) ? 0x7FFFFFFFu : (uint32_t)timeout_ms;
    return sx_console_wait_keys_until(s->con, seen, ms);
}

/* ConsoleIO.capitals_changed, on the kernel thread: keep the mode for the typing thread. */
static void io_capitals_changed(void *ctx, bool on, uint8_t escape)
{
    SxSession *s = ctx;
    SDL_SetAtomicInt(&s->capitals, (on ? 0x100 : 0) | escape);
}

/* sx_console_set_key_turn: a typed byte as SINTRAN III keeps it - a capital letter while 52B bit 0
 * is on, turned when it is typed (nd-lang probe GTOX, lane 2; BUGS S26). Parity is added when it is
 * read (key_as_read). */
static uint16_t key_typed(void *ctx, uint16_t key)
{
    const SxSession *s = ctx;
    const int caps = SDL_GetAtomicInt((SDL_AtomicInt *)&s->capitals);
    return mon_capital_when_typed((uint8_t)key, (caps & 0x100) != 0, (uint8_t)(caps & 0xFF), false);
}

static bool io_is_typed(void *ctx)
{
    (void)ctx;
    return true; /* keys a person presses in the window */
}

/* ---- a TAD's console while a program of the runner runs on it (PLAN G14) ----
 *
 * While a program runs on a TAD, the TAD's MonSession has the runner session's io as its console,
 * and each call goes on to the link's own console (ndmonlib mon_tad_driver.c, l->console). That
 * way the runner session is found from the MonSession (any_session), as a window's is, and the
 * program's waits for its terminal set `reading` as wait_keys does for a window. The link's console
 * is put back when the program's session ends (tad_release_call) or the connection goes
 * (sx_session_tad_release, before ndmonlib closes the link). link_io NULL: the link is gone, a read
 * gives no byte and a write is dropped. Reads and writes come on the kernel thread, the waits on
 * the program's thread. */

static const ConsoleIO *tad_link(const SxSession *s)
{
    return SDL_GetAtomicPointer((void **)&s->link_io);
}

static void tad_write_char(void *ctx, int ch)
{
    const ConsoleIO *l = tad_link(ctx);
    if (l != NULL && l->write_char != NULL)
    {
        l->write_char(l->context, ch);
    }
}

static int tad_read_char(void *ctx)
{
    const ConsoleIO *l = tad_link(ctx);
    return (l != NULL && l->read_char != NULL) ? l->read_char(l->context) : -1;
}

static bool tad_char_available(void *ctx)
{
    const ConsoleIO *l = tad_link(ctx);
    return l != NULL && l->char_available != NULL && l->char_available(l->context);
}

/* A wait for the partner's bytes: the program waits for its terminal, as wait_keys. */
static int tad_wait_for_input(void *ctx)
{
    SxSession *s = ctx;
    const ConsoleIO *l = tad_link(s);
    if (l == NULL || l->wait_for_input == NULL)
    {
        return 0; /* no byte can come */
    }
    SDL_SetAtomicInt(&s->reading, 1);
    const int rc = l->wait_for_input(l->context);
    SDL_SetAtomicInt(&s->reading, 0);
    return rc;
}

/* A wait for time that a byte ends (104B): not a read, as io_wait_for_input_until. */
static int tad_wait_for_input_until(void *ctx, size_t seen, int64_t timeout_ms)
{
    const ConsoleIO *l = tad_link(ctx);
    if (l == NULL || l->wait_for_input_until == NULL)
    {
        return -1; /* no byte can come */
    }
    return l->wait_for_input_until(l->context, seen, timeout_ms);
}

/* ---- runner and sessions ---- */

/* The runner session whose own record m is (create() below: mon is &own, the console is the
 * session's io); NULL for any other session on ndmonlib's list, such as a TAD's (tad/tad.c makes
 * those, with the link's console). */
static SxSession *own_session(const struct MonSession *m)
{
    const ConsoleIO *io = (m != NULL) ? m->console : NULL;
    if (io == NULL || io->read_char != io_read_char)
    {
        return NULL;
    }
    SxSession *s = io->context;
    return (s->mon == m) ? s : NULL;
}

/* own_session, and also a TAD's session while a program of the runner runs on it (its console is
 * then the runner session's io, with tad_read_char). */
static SxSession *any_session(const struct MonSession *m)
{
    SxSession *s = own_session(m);
    if (s != NULL)
    {
        return s;
    }
    const ConsoleIO *io = (m != NULL) ? m->console : NULL;
    if (io == NULL || io->read_char != tad_read_char)
    {
        return NULL;
    }
    s = io->context;
    return (s->mon == m) ? s : NULL;
}

/* The program a session runs (mon175.h), on the kernel thread while the program waits for its
 * call. A session of ours is known by its console. */
static const SxMon175Caller *find_caller(const struct MonSession *mon)
{
    const SxSession *s = own_session(mon);
    return (s != NULL && s->caller.owner != 0) ? &s->caller : NULL;
}

/* Terminal 1's kept console for sx_runner_terminal_output, which has no runner: ndmonlib's
 * terminal-output hook is one for the whole program (mon_set_terminal_output), and the RT
 * programs' output passes no host (nd100.c). Set by sx_runner_set_console. */
static void *s_console1; /* through SDL_GetAtomicPointer and its kin only */

void sx_runner_terminal_output(void *host, uint16_t terminal_no, const uint8_t *bytes,
                               size_t count)
{
    (void)host;
    if (bytes == NULL)
    {
        return;
    }
    /* Windows and network lines are made by create() below; a TAD's session (tad/tad.c) has
     * the link as its console and no window: its bytes are dropped here, as another terminal's
     * with no window. */
    for (MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == terminal_no)
        {
            const SxSession *s = own_session(m);
            if (s != NULL)
            {
                (void)sx_console_write(s->con, (const char *)bytes, count); /* takes a lock only */
            }
            else if (m->console != NULL && m->console->write_char != NULL)
            {
                /* A TAD's session (tad/tad.c): the bytes go to its console, the link's (or the
                 * runner session's io over it while a program runs), on this thread as every
                 * other byte to that console. They leave in the TAD's next letter, as a running
                 * program's own text does (ndmonlib mon_tad_driver.c; when SINTRAN sends text
                 * written from another terminal is not measured). */
                for (size_t i = 0; i < count; i++)
                {
                    m->console->write_char(m->console->context, bytes[i]);
                }
            }
            return;
        }
    }
    /* No session has the terminal: terminal 1's bytes go to its kept console
     * (sx_runner_set_console); another terminal's have no window to show them and are dropped. */
    SxConsole *console1 = SDL_GetAtomicPointer(&s_console1);
    if (terminal_no == SX_CONSOLE_TERMINAL && console1 != NULL)
    {
        (void)sx_console_write(console1, (const char *)bytes, count);
    }
}

/* ---- the time slicer (ndmonlib mon_slicer.h) ---- */

void sx_session_note_p(struct MonSession *m, uint16_t p)
{
    if (m == NULL || !m->listed)
    {
        return;
    }
    SxSession *s = any_session(m);
    if (s == NULL)
    {
        return; /* not a session of the runner's: its P is not kept */
    }
    SDL_SetAtomicInt(&s->nd100_p, (int)p + 1);
}

/* What a logged-in terminal's program does now, for the slicer; on the kernel thread. The session
 * being served runs a call or a command now: READY. A program that waits for a key: IO-WAIT. A
 * program running: READY, and on the CPU when it is an ND-100 program (ENT13 counts levels 1 and 4,
 * the ND-100's own; an ND-500 program's time is the ND-500's). No program: the @ prompt waits for
 * its line: IO-WAIT. P is the ND-100 program's own, read by its thread at its last MON call or
 * break poll (sx_session_note_p); the segments stay 0: a program sintranx runs in nd100x has no
 * SINTRAN segment numbers (owner's rule of 2026-12-09: real layout, own contents). */
static void slicer_now(void *ctx, MonSession *m, MonSlicerNow *out)
{
    (void)ctx;
    out->state = MON_SLICER_IO_WAIT;
    if (!m->listed)
    {
        out->state = (m == mon_session()) ? MON_SLICER_READY : MON_SLICER_IO_WAIT;
        return;
    }
    SxSession *s = any_session(m);
    if (s == NULL)
    {
        return; /* a TAD's session with no program running: its @ prompt waits for the line */
    }
    SDL_LockMutex(s->result_lock);
    const bool running = s->caller.owner != 0;
    const bool nd100 = running && s->caller.sub != NULL && s->caller.sub->machine == SX_MACHINE_ND100;
    SDL_UnlockMutex(s->result_lock);
    const bool reading = SDL_GetAtomicInt(&s->reading) != 0;
    const int p = SDL_GetAtomicInt(&s->nd100_p);
    if (nd100 && p != 0)
    {
        out->p_known = true;
        out->p = (uint16_t)(p - 1);
    }
    if (m == mon_session())
    {
        out->state = MON_SLICER_READY;
        return;
    }
    if (running && !reading)
    {
        out->state = MON_SLICER_READY;
        out->on_cpu = nd100;
    }
}

static int line_typed_call(void *arg)
{
    SxSession *s = arg;
    mon_slicer_line_typed(s->mon);
    return 0;
}

void sx_session_line_typed(SxRunner *r, SxSession *s)
{
    if (r != NULL && s != NULL)
    {
        (void)sx_kernel_call(r->kernel, line_typed_call, s, NULL);
    }
}

/* Every 20 ms on the kernel thread: one basic time unit (RTSLI every 25th). */
static void slicer_clock(void *ctx)
{
    (void)ctx;
    mon_slicer_tick();
}

static int install_window_call(void *arg)
{
    const SxRunner *r = arg;
    mon_set_terminal_output(sx_runner_terminal_output, arg);
    mon_slicer_set_host(slicer_now, NULL);
    /* RT programs: their device-1 output goes to terminal 1's window the same way (nd100.h) */
    if (sx_nd100_rt_attach(r->subsystems, sx_runner_terminal_output) != 0)
    {
        return -1;
    }
    return sx_mon175_install(find_caller);
}

/* The machines, as `nd100x --shell` and `nd500x --shell` have them, the native subsystem, and
 * the window call. */
static int bring_up(SxRunner *r, char *why, size_t whyn)
{
    r->subsystems = sx_subsystems_create(r->kernel);
    if (sx_subsystems_add(r->subsystems, sx_nd100_subsystem(), why, whyn) != 0 ||
        sx_subsystems_add(r->subsystems, sx_nd100_rt_subsystem(), why, whyn) != 0 ||
        sx_subsystems_add(r->subsystems, sx_nd500_subsystem(), why, whyn) != 0 ||
        sx_subsystems_add(r->subsystems, sx_snx_subsystem(), why, whyn) != 0 ||
        sx_subsystems_add(r->subsystems, sx_native_subsystem(), why, whyn) != 0)
    {
        return -1;
    }
    int res = -1;
    if (sx_kernel_call(r->kernel, install_window_call, r, &res) != 0 || res != 0)
    {
        (void)snprintf(why, whyn, "the window call was not installed");
        return -1;
    }
    /* SINTRAN's clock: 20 ms basic time units, idle or not (ICLK steps the time queue on every tick) */
    sx_nd100_set_note_p(sx_session_note_p);
    sx_kernel_set_clock(r->kernel, slicer_clock, NULL, 20u);
    return 0;
}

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
    if (bring_up(r, why, whyn) != 0)
    {
        sx_runner_destroy(r);
        return NULL;
    }
    return r;
}

void sx_runner_destroy(SxRunner *r)
{
    if (r == NULL)
    {
        return;
    }
    sx_kernel_set_clock(r->kernel, NULL, NULL, 0u); /* the clock reads the sessions: off first */
    sx_subsystems_destroy(r->subsystems);
    if (r->console1 != NULL)
    {
        (void)SDL_CompareAndSwapAtomicPointer(&s_console1, r->console1, NULL);
    }
    SDL_free(r);
}

void sx_runner_set_tad(SxRunner *r, struct SxTad *tad)
{
    if (r != NULL)
    {
        r->tad = tad;
    }
}

struct SxTad *sx_runner_tad(SxRunner *r)
{
    return (r != NULL) ? r->tad : NULL;
}

SxKernel *sx_runner_kernel(SxRunner *r)
{
    return (r != NULL) ? r->kernel : NULL;
}

const char *sx_runner_root(const SxRunner *r)
{
    return (r != NULL) ? r->root : ".";
}

/* On the kernel thread: 1 when the root's USERS.JSON names the user (mon_config.h). */
static int user_check_call(void *arg)
{
    const char *user = arg;
    unsigned dir_index = 0;
    unsigned user_index = 0;
    return mon_config_get_user_index(user, &dir_index, &user_index);
}

int sx_runner_check_user(SxRunner *r, const char *user, char *why, size_t whyn)
{
    if (r == NULL || user == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (user[0] == '\0' || strlen(user) >= MON_USER_NAME_MAX)
    {
        (void)snprintf(why, whyn, "user name '%s': empty or too long", user);
        return -1;
    }
    int res = -1;
    if (sx_kernel_call(r->kernel, user_check_call, (void *)user, &res) != 0 || res != 1)
    {
        (void)snprintf(why, whyn, "user '%s' is not in the root's USERS.JSON", user);
        return -1;
    }
    return 0;
}

void sx_runner_set_procs(SxRunner *r, SxProcTable *t)
{
    if (r != NULL)
    {
        r->procs = t;
        sx_subsystems_set_procs(r->subsystems, t);
    }
}

SxSubsystems *sx_runner_subsystems(SxRunner *r)
{
    return (r != NULL) ? r->subsystems : NULL;
}

/* ndmonlib's program starter for this session (MonSessionHooks.start_program; kernel thread, the
 * session served): 70B from an ND-100 program with a line that is no command (mon_command.h,
 * mon_command_line_nd100). The name is found as at the @ prompt (mon_file_find_program: the
 * user's files, then SYSTEM's, a (DIR:USER) part as given); found: noted, and run_one starts
 * it once the caller has ended (0). NO SUCH FILE NAME: 1, ndmonlib prints SINTRAN III's text.
 * Anything else: -1, the caller stops by name with ndmonlib's reason. */
static int start_program_hook(void *host, const char *name, const char *args)
{
    SxSession *s = host;
    char path[sizeof s->next_path];
    char why[256];
    const int r = mon_file_find_program(name, path, sizeof path, why, sizeof why);
    if (r == MON_ERR_NO_SUCH_FILE_NAME)
    {
        return 1;
    }
    if (r != 0)
    {
        return -1;
    }
    /* Counted as an open for read, as mon_command_program counts a load from the @ prompt. */
    const char *dot = strrchr(path, '.');
    if (dot != NULL && (SDL_strcasecmp(dot, ".PROG") == 0 || SDL_strcasecmp(dot, ".BPUN") == 0) &&
        mon_file_program_loaded(path, why, sizeof why) != 0)
    {
        return -1;
    }
    SDL_LockMutex(s->result_lock);
    (void)snprintf(s->next_path, sizeof s->next_path, "%s", path);
    (void)snprintf(s->next_args, sizeof s->next_args, "%s", (args != NULL) ? args : "");
    s->next_pending = true;
    SDL_UnlockMutex(s->result_lock);
    return 0;
}

/* ndmonlib's 317B starter for this session (MonSessionHooks.execute_command; kernel thread, the
 * session served): an ND-500 program's 317B line that names a program (ndmonlib
 * mon_317B_ExecuteCommand, mon_command_execute_317, as measured on lane 2 in nd-lang
 * docs/measurements/moncall-317b-2026-11-30.md: the caller does not come back). ndmonlib has
 * found the file already (dom_path, a host path); it is noted here as the session's next program,
 * the same queue start_program_hook fills for 70B, and sx_run_program starts it once the caller
 * has ended (0). No second command processor: the line was read by ndmonlib's. */
static int execute_command_hook(void *host, void *cpu, void *machine, const char *dom_path,
                                const char *args)
{
    (void)cpu;
    (void)machine;
    SxSession *s = host;
    if (dom_path == NULL || dom_path[0] == '\0' || strlen(dom_path) >= sizeof s->next_path)
    {
        return -1;
    }
    SDL_LockMutex(s->result_lock);
    (void)snprintf(s->next_path, sizeof s->next_path, "%s", dom_path);
    (void)snprintf(s->next_args, sizeof s->next_args, "%s", (args != NULL) ? args : "");
    s->next_pending = true;
    SDL_UnlockMutex(s->result_lock);
    return 0;
}

/* ndmonlib's 70B runner for this session (MonSessionHooks.call_command; kernel thread, the session
 * served): an ND-500 program's 70B CallCommand line. It is carried out by ndmonlib's own
 * mon_command_run, as nd500x's shell does (nd500x_shell.c, shell_call_command): no second command
 * processor. ndmonlib's 70B turns the answer into what SINTRAN III gave (174B for a name that is no
 * command, a stop by name for a command not built). Without it ndmonlib stopped the caller with
 * "no command runner in this frontend" (LINKAGE-LOAD-H02, SET-FI-ACC, 2026-12-22). */
static int call_command_hook(void *host, void *cpu, void *machine, const char *command, char *why,
                             size_t why_max)
{
    (void)host;
    (void)cpu;
    (void)machine;
    return mon_command_run(command, why, why_max);
}

static int session_init_call(void *arg)
{
    SxSession *s = arg;
    mon_session_init(s->mon);
    s->mon->console = &s->io;
    /* A program this session's programs start through 70B or 317B is run by sx_run_program, and an
     * ND-500 program's 70B line by ndmonlib's mon_command_run; the other hooks stay the
     * process-wide ones (NULL). */
    const MonSessionHooks hooks = {.host = s,
                                   .execute_command = execute_command_hook,
                                   .call_command = call_command_hook,
                                   .start_program = start_program_hook};
    mon_session_set_hooks(s->mon, &hooks);
    /* BACKSPACE (010, CTRL-H, as a VT100 sends it) rubs out the last character in every line a
     * program reads through SINTRAN's editor, as at the @ prompt (owner, 2026-12-13); SINTRAN's
     * own CTRL-H, the copy of the rest of the old line, is not reached (mon_line_edit.h). */
    s->mon->line_edit.backspace_deletes = true;
    mon_console_capitals_now(s->mon); /* the copy key_typed uses */
    /* No user yet: terminal 1 before its log-in (sx_session_console_login); mon_login_done sets it. */
    if (s->user[0] != 0 && mon_session_set_user(s->mon, s->user) != MON_PASSWORD_OK)
    {
        return -1;
    }
    /* A number of its own, so a scratch file of its own (mon_session.h). */
    if (!s->on_terminal)
    {
        return 0;
    }
    if (s->terminal_want != 0u || s->runner->console1 == NULL)
    {
        return (mon_session_add(s->mon, s->terminal_want) != 0) ? 0 : -1;
    }
    /* Terminal 1 is the console's (sx_runner_set_console): the first other free terminal of the
     * system's list, a TAD never (as mon_session_add with 0 picks). */
    const MonSystem *sys = mon_system();
    for (size_t i = 0; i < sys->terminal_count; i++)
    {
        const uint16_t n = sys->terminals[i];
        if (n != SX_CONSOLE_TERMINAL && !mon_terminal_is_tad(n) && mon_session_add(s->mon, n) != 0)
        {
            return 0;
        }
    }
    return -1;
}

static SxSession *create(SxRunner *r, SxConsole *con, const char *user, uint32_t login,
                         bool on_terminal, uint16_t terminal_want)
{
    if (r == NULL || con == NULL || user == NULL || strlen(user) >= MON_USER_NAME_MAX)
    {
        return NULL;
    }
    SxLogins *logins = sx_procs_logins(r->procs);
    if (sx_login_take(logins, login) != 0)
    {
        return NULL;
    }
    SxSession *s = SDL_calloc(1, sizeof *s);
    if (s == NULL)
    {
        sx_login_give(logins, login);
        return NULL;
    }
    s->con = con;
    s->runner = r;
    s->on_terminal = on_terminal;
    s->terminal_want = terminal_want;
    s->login = login;
    (void)snprintf(s->user, sizeof s->user, "%s", user);
    s->mon = &s->own;
    s->result_lock = SDL_CreateMutex();
    if (s->result_lock == NULL)
    {
        sx_login_give(logins, login);
        SDL_free(s);
        return NULL;
    }
    s->io.read_char = io_read_char;
    s->io.write_char = io_write_char;
    s->io.char_available = io_char_available;
    s->io.context = s;
    s->io.wait_for_input = io_wait_for_input;
    s->io.peek_char = io_peek_char;
    s->io.discard_typeahead = io_discard_typeahead;
    s->io.peek_waiting = io_peek_waiting;
    s->io.wait_for_new_input = io_wait_for_new_input;
    s->io.wait_for_input_until = io_wait_for_input_until;
    s->io.is_typed = io_is_typed;
    /* io_read_char gives typed bytes with the even-parity bit, as lane 2's terminal card does
     * (key_as_read). */
    s->io.even_parity = true;
    /* Keys reach the console's queue on the window's thread, where no ndmonlib call may be made;
     * the capital-letter turn is made there with a copy of the mode (key_typed,
     * io_capitals_changed), when the key is typed, as SINTRAN III makes it (BUGS S26). */
    s->io.converts_when_typed = true;
    s->io.capitals_changed = io_capitals_changed;
    SDL_SetAtomicInt(&s->capitals, 033); /* off, ESCAPE: until ndmonlib gives the mode */
    int res = -1;
    if (sx_kernel_call(r->kernel, session_init_call, s, &res) != 0 || res != 0)
    {
        sx_login_give(logins, login);
        SDL_DestroyMutex(s->result_lock);
        SDL_free(s);
        return NULL;
    }
    sx_console_set_key_turn(con, key_typed, s);
    return s;
}

SxSession *sx_session_create(SxRunner *r, SxConsole *con, const char *user, uint32_t login)
{
    return create(r, con, user, login, true, 0u);
}

/* Kernel thread: the TAD's console becomes the session's io over the link's console. */
typedef struct
{
    SxSession *s;
    SxSession **record;
} TadHook;

static int tad_hook_call(void *arg)
{
    TadHook *h = arg;
    SxSession *s = h->s;
    /* The TAD's record of the session is set here, in the same kernel call as the hook, so the
     * link's end (MON_TAD_EV_DISCONNECTED, on this thread) never finds the console hooked and the
     * session not yet recorded: it then lets go of the link (sx_session_tad_release) first. */
    if (h->record != NULL)
    {
        *h->record = s;
    }
    const ConsoleIO *l = s->mon->console;
    if (l == NULL)
    {
        return 0; /* the link went before the program started: reads give no byte */
    }
    s->io = *l; /* the flags (even_parity, converts_when_typed) as the link has them */
    s->io.context = s;
    s->io.write_char = (l->write_char != NULL) ? tad_write_char : NULL;
    s->io.read_char = tad_read_char; /* also the mark any_session looks for */
    s->io.char_available = (l->char_available != NULL) ? tad_char_available : NULL;
    s->io.wait_for_input = (l->wait_for_input != NULL) ? tad_wait_for_input : NULL;
    s->io.wait_for_input_until = (l->wait_for_input_until != NULL) ? tad_wait_for_input_until : NULL;
    /* The link's console gives no other call (mon_tad_link_open); one it gave would have the
     * link's context, not ours, so none is taken over. */
    s->io.peek_char = NULL;
    s->io.discard_typeahead = NULL;
    s->io.peek_waiting = NULL;
    s->io.wait_for_new_input = NULL;
    s->io.is_typed = NULL;
    s->io.line_gone = NULL;
    s->io.write_echo = NULL;
    s->io.capitals_changed = NULL;
    SDL_SetAtomicPointer((void **)&s->link_io, (void *)l);
    s->mon->console = &s->io;
    return 0;
}

/* Kernel thread: the TAD's console is the link's again (when the session's io is still there). */
static int tad_release_call(void *arg)
{
    SxSession *s = arg;
    const ConsoleIO *l = tad_link(s);
    SDL_SetAtomicPointer((void **)&s->link_io, NULL);
    if (s->mon->console == &s->io)
    {
        s->mon->console = (ConsoleIO *)l;
    }
    mon_wait_wake(); /* a wait of the program on the old link looks again and ends */
    return 0;
}

void sx_session_tad_release(SxSession *s)
{
    if (s != NULL && s->tad)
    {
        (void)tad_release_call(s);
    }
}

MonSession *sx_session_mon(SxSession *s)
{
    return (s != NULL) ? s->mon : NULL;
}

bool sx_session_tad_linked(const SxSession *s)
{
    return s != NULL && s->tad && tad_link(s) != NULL;
}

int sx_runner_slicer_now(struct MonSession *m, MonSlicerNow *out)
{
    if (m == NULL || out == NULL)
    {
        return -1;
    }
    memset(out, 0, sizeof *out);
    slicer_now(NULL, m, out);
    return 0;
}

SxSession *sx_session_create_tad(SxRunner *r, MonSession *mon, uint32_t login, SxSession **record)
{
    if (r == NULL || mon == NULL || mon->console == NULL)
    {
        return NULL;
    }
    SxSession *s = SDL_calloc(1, sizeof *s);
    if (s == NULL)
    {
        return NULL;
    }
    s->mon = mon;
    s->tad = true;
    s->runner = r;
    s->on_terminal = true; /* the TAD's number (mon->terminal_no), given by TADADM */
    s->terminal_want = mon->terminal_no;
    s->login = login;
    (void)snprintf(s->user, sizeof s->user, "%s", mon->user);
    s->result_lock = SDL_CreateMutex();
    if (s->result_lock == NULL)
    {
        SDL_free(s);
        return NULL;
    }
    TadHook h = {s, record};
    (void)sx_kernel_call(r->kernel, tad_hook_call, &h, NULL);
    return s;
}

SxSession *sx_session_create_plain(SxRunner *r, SxConsole *con, const char *user, uint32_t login)
{
    return create(r, con, user, login, false, 0u);
}

void sx_runner_set_console(SxRunner *r, SxConsole *con)
{
    if (r != NULL)
    {
        r->console1 = con;
        SDL_SetAtomicPointer(&s_console1, con);
    }
}

SxConsole *sx_runner_console(const SxRunner *r)
{
    return (r != NULL) ? r->console1 : NULL;
}

SxSession *sx_session_create_console(SxRunner *r, const char *user, uint32_t login)
{
    if (r == NULL || r->console1 == NULL)
    {
        return NULL;
    }
    return create(r, r->console1, user, login, true, SX_CONSOLE_TERMINAL);
}

/* ---- terminal 1's log-in (sx_session_console_login) ---- */

#define CONSOLE_ESCAPE  033
#define CONSOLE_TICK_MS 15000u /* mon_login.h: mon_login_tick every 15 s */

typedef struct
{
    SxSession *s;
    MonLogIn *l;
    uint8_t byte;
    bool right;
} ConsoleLoginJob;

static int console_begin_call(void *arg)
{
    ConsoleLoginJob *j = arg;
    mon_login_begin(j->l, j->s->mon);
    return 0;
}

static int console_byte_call(void *arg)
{
    ConsoleLoginJob *j = arg;
    return mon_login_byte(j->l, j->byte);
}

static int console_tick_call(void *arg)
{
    ConsoleLoginJob *j = arg;
    return mon_login_tick(j->l);
}

static int console_done_call(void *arg)
{
    ConsoleLoginJob *j = arg;
    const int rc = mon_login_done(j->l, j->right);
    if (rc == MON_LOGIN_IN)
    {
        /* The name as ndmonlib set it (mon_session_set_user), for the shell and the task list. */
        (void)snprintf(j->s->user, sizeof j->s->user, "%s", j->s->mon->user);
    }
    return rc;
}

/* Wait the delay ndmonlib gives a wrong attempt, or until the console closes. Keys typed in the
 * meantime stay in the console's queue (mon_login.h: they are the host's to hold). false: closed. */
static bool console_delay(SxConsole *con, uint32_t ms)
{
    const Uint64 end = SDL_GetTicks() + ms;
    for (Uint64 now = SDL_GetTicks(); now < end; now = SDL_GetTicks())
    {
        /* seen = SIZE_MAX: no key count wakes it, only the time, a wake or the close */
        if (sx_console_wait_keys_until(con, SIZE_MAX, (uint32_t)(end - now)) < 0)
        {
            return false;
        }
    }
    return true;
}

/* Until ESCAPE: every other key is dropped and nothing is printed (lane 2, terminal 1 with nobody
 * logged in). false: the console closed. The wait goes through sx_console_wait_keys, so that it
 * counts as a reader waiting (sx_console_key_waits): a watcher that types only when the terminal
 * reads sees this wait too (sx_console_read_key is not counted, and test run/console_login waited
 * its whole 30 s for it, BUGS S83). */
static bool console_wait_escape(SxConsole *con)
{
    for (;;)
    {
        const int more = sx_console_wait_keys(con, 0);
        const int key = sx_console_poll_key(con);
        if (key == CONSOLE_ESCAPE)
        {
            return true;
        }
        /* No key: closed (no more can come), or sx_console_wake - wait again unless closed. */
        if (key < 0 && more == 0 && sx_console_wait_keys_until(con, 0, 0) < 0)
        {
            return false;
        }
    }
}

/* One log-in on a session made for it: MON_LOGIN_IN, MON_LOGIN_ABORTED, or -1 when the console
 * closed or a kernel call failed. */
static int console_login_once(SxRunner *r, SxConsole *con, SxSession *s)
{
    MonLogIn l;
    ConsoleLoginJob j = {.s = s, .l = &l};
    int rc = MON_LOGIN_MORE;
    if (sx_kernel_call(r->kernel, console_begin_call, &j, NULL) != 0)
    {
        return -1;
    }
    Uint64 tick_at = SDL_GetTicks() + CONSOLE_TICK_MS;
    for (;;)
    {
        const Uint64 now = SDL_GetTicks();
        const int got =
            (now < tick_at) ? sx_console_wait_keys_until(con, 0, (uint32_t)(tick_at - now)) : 0;
        if (got < 0)
        {
            return -1;
        }
        if (got == 0 && SDL_GetTicks() < tick_at)
        {
            continue; /* woken (sx_console_wake) before the 15 s were up */
        }
        if (got == 0)
        {
            tick_at = SDL_GetTicks() + CONSOLE_TICK_MS;
            if (sx_kernel_call(r->kernel, console_tick_call, &j, &rc) != 0)
            {
                return -1;
            }
            if (rc == MON_LOGIN_ABORTED)
            {
                return rc;
            }
            continue;
        }
        const int key = sx_console_poll_key(con);
        if (key < 0 || key > 0377)
        {
            continue; /* an SX_KEY_ code (cursor, editing): the log-in reads bytes only */
        }
        j.byte = (uint8_t)key;
        if (sx_kernel_call(r->kernel, console_byte_call, &j, &rc) != 0)
        {
            return -1;
        }
        if (rc != MON_LOGIN_CHECK)
        {
            continue;
        }
        /* The slow hash on this thread, not on the kernel's (password.h). */
        const SxPasswordAnswer a = sx_password_check(r, l.user, l.password);
        sx_password_wipe(l.password, sizeof l.password);
        if (a == SX_PASSWORD_WORD_ONLY || a == SX_PASSWORD_ERROR)
        {
            /* Not let in, and the log says why by name: choosing a password at terminal 1 is
             * not built; a broken USERS.JSON is named by sx_password_check's own log line. */
            SDL_Log("terminal 1 log-in of %s refused: %s", l.user,
                    (a == SX_PASSWORD_ERROR) ? "the password check failed (see the line above)"
                                             : "the user must choose a password first (not built)");
        }
        j.right = (a == SX_PASSWORD_RIGHT || a == SX_PASSWORD_NONE);
        if (!j.right && !console_delay(con, mon_login_delay_ms(&l)))
        {
            return -1;
        }
        if (sx_kernel_call(r->kernel, console_done_call, &j, &rc) != 0)
        {
            return -1;
        }
        if (rc == MON_LOGIN_IN)
        {
            return rc;
        }
    }
}

SxSession *sx_session_console_login(SxRunner *r, uint32_t login)
{
    if (r == NULL || r->console1 == NULL)
    {
        return NULL;
    }
    SxConsole *con = r->console1;
    for (;;)
    {
        if (!console_wait_escape(con))
        {
            return NULL;
        }
        SxSession *s = create(r, con, "", login, true, SX_CONSOLE_TERMINAL);
        if (s == NULL)
        {
            return NULL;
        }
        const int rc = console_login_once(r, con, s);
        if (rc == MON_LOGIN_IN)
        {
            return s;
        }
        sx_session_destroy(r, s);
        if (rc < 0)
        {
            return NULL;
        }
        /* MON_LOGIN_ABORTED: nobody logged in; the terminal is free and waits for ESCAPE again */
    }
}

int sx_session_terminal_relogin(SxRunner *r, SxSession *s)
{
    if (r == NULL || s == NULL || s->con == NULL)
    {
        return -1;
    }
    for (;;)
    {
        if (!console_wait_escape(s->con))
        {
            return -1;
        }
        const int rc = console_login_once(r, s->con, s);
        if (rc == MON_LOGIN_IN)
        {
            return 0;
        }
        if (rc < 0)
        {
            return -1;
        }
        /* MON_LOGIN_ABORTED: nobody logged in; the terminal waits for ESCAPE again */
    }
}

/* What the session holds is given back (files, reservations, its scratch file). The written pages
 * of an ND-500 file mapped as a segment were brought back by the program's own end. */
static int session_end_call(void *arg)
{
    SxSession *s = arg;
    /* A session that ends with its user still logged in (the desktop's log-out, a closed terminal) gives the
     * log-in's enter back, as SINTRAN's LOGOUT takes 1 off the user's enter count (lane 2, the silent lane
     * 2026-12-24, RLUSE 115020B; ndmonlib mon_session_set_user with NULL). After a LOGOUT nothing is left to
     * give back. */
    (void)mon_session_set_user(s->mon, NULL);
    mon_session_end(s->mon);
    mon_session_remove(s->mon);
    return 0;
}

void sx_session_set_line(SxSession *s, void (*room)(void *ctx, const volatile int *stop),
                         void *ctx)
{
    if (s != NULL)
    {
        s->room = room;
        s->room_ctx = ctx;
    }
}

void sx_session_wait_room(SxSession *s)
{
    static const volatile int never = 0; /* the line's own end ends the wait */
    if (s != NULL && s->room != NULL)
    {
        s->room(s->room_ctx, &never);
    }
}

bool sx_session_is_line(const SxSession *s)
{
    return s != NULL && s->room != NULL;
}

bool sx_runner_terminal_is_line(SxRunner *r, uint16_t terminal_no)
{
    if (r == NULL)
    {
        return false;
    }
    /* The same walk as sx_runner_terminal_output: the first session on ndmonlib's list with the
     * number holds the terminal. */
    for (MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == terminal_no)
        {
            return sx_session_is_line(any_session(m));
        }
    }
    return false;
}

void sx_session_destroy(SxRunner *r, SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    if (s->tad)
    {
        /* The TAD's record stays: the TAD ends it at its own log-out (tad/tad.c). Its console
         * is the link's again first. */
        (void)sx_kernel_call(r->kernel, tad_release_call, s, NULL);
        SDL_DestroyMutex(s->result_lock);
        SDL_free(s);
        return;
    }
    if (r != NULL)
    {
        (void)sx_kernel_call(r->kernel, session_end_call, s, NULL);
        sx_login_give(sx_procs_logins(r->procs), s->login);
    }
    /* Its ND-100 memory goes with it: after LOGOUT and a new log-in lane 2 did not have what the
     * user left (nd-lang docs/measurements/load-place-goto-2026-12-10.md section 4). */
    sx_console_drop_key_turn(s->con, s);
    sx_nd100_session_forget(s->mon);
    SDL_DestroyMutex(s->result_lock);
    SDL_free(s);
}

typedef struct
{
    SxSession *s;
    int (*fn)(const char *, char *, size_t);
    const char *params;
    char *why;
    size_t whyn;
} CommandJob;

static int command_call(void *arg)
{
    CommandJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = j->fn(j->params, j->why, j->whyn);
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_command(SxRunner *r, SxSession *s, const char *command, const char *params,
                       char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (command == NULL || params == NULL)
    {
        (void)snprintf(why, whyn, "bad argument");
        return -1;
    }
    CommandJob j = {s, NULL, params, why, whyn};
    if (strcmp(command, "CREATE-FILE") == 0)
    {
        j.fn = mon_command_create_file;
    }
    else if (strcmp(command, "DELETE-FILE") == 0)
    {
        j.fn = mon_command_delete_file;
    }
    else if (strcmp(command, "TERMINAL-MODE") == 0)
    {
        j.fn = mon_command_terminal_mode;
    }
    else if (strcmp(command, "LIST-FILES") == 0)
    {
        j.fn = mon_command_list_files;
    }
    else if (strcmp(command, "COPY-FILE") == 0)
    {
        j.fn = mon_command_copy_file;
    }
    else
    {
        return 1;
    }
    if (r == NULL || s == NULL)
    {
        (void)snprintf(why, whyn, "no SINTRAN session for this terminal");
        return -1;
    }
    int rc = -1;
    if (sx_kernel_call(r->kernel, command_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread did not take the call");
        return -1;
    }
    if (rc == MON_COMMAND_REMOTE)
    {
        /* A name on another system: ndmonlib began a job and returned. This thread waits for its
         * end, the kernel thread runs everybody else's calls meanwhile (ndmonlib BUGS.md M119). */
        MonCommandStep step;
        memset(&step, 0, sizeof step);
        rc = sx_session_line_remote_wait(r, s, &step, NULL, NULL);
        if (rc != MON_COMMAND_DONE)
        {
            (void)snprintf(why, whyn, "%s", step.why);
        }
    }
    if (rc == MON_COMMAND_ASK)
    {
        return 2;
    }
    return (rc == MON_COMMAND_DONE) ? 0 : -1;
}

typedef struct
{
    SxSession *s;
    const char *line;
    char *path;
    size_t pathn;
    const char *args;
    char *why;
    size_t whyn;
} ProgramJob;

static int program_call(void *arg)
{
    ProgramJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = mon_command_program(j->line, j->path, j->pathn, &j->args, j->why, j->whyn);
    if (rc == MON_COMMAND_START_REENTRANT)
    {
        const MonReentrant *f = mon_command_reentrant_found();
        if (f != NULL)
        {
            j->s->found = *f;
        }
        else
        {
            (void)snprintf(j->why, j->whyn, "ndmonlib named a reentrant subsystem and gave none");
            (void)mon_session_serve(before);
            return MON_COMMAND_NOT_SUPPORTED;
        }
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_program(SxRunner *r, SxSession *s, const char *line, char *path, size_t pathn,
                       const char **args, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (r == NULL || s == NULL || line == NULL || path == NULL || pathn == 0 || args == NULL)
    {
        (void)snprintf(why, whyn, "no SINTRAN session for this terminal");
        return -1;
    }
    path[0] = '\0';
    ProgramJob j = {s, line, path, pathn, NULL, why, whyn};
    int rc = -1;
    if (sx_kernel_call(r->kernel, program_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread did not take the call");
        return -1;
    }
    if (rc == MON_COMMAND_START_PROGRAM)
    {
        *args = (j.args != NULL) ? j.args : "";
        return 1;
    }
    if (rc == MON_COMMAND_START_REENTRANT)
    {
        /* RECOVER found the word in the reentrant subsystem table (ndmonlib reentrant_lookup):
         * the subsystem runs, no file is looked at (nd-lang
         * docs/measurements/reentrant-subsystem-start-2026-12-09.md section 2). */
        (void)snprintf(path, pathn, "%s", s->found.name);
        *args = (j.args != NULL) ? j.args : "";
        return 2;
    }
    return (rc == MON_COMMAND_DONE) ? 0 : -1;
}

static int ambiguous_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(s->mon);
    mon_command_prompt_ambiguous();
    (void)mon_session_serve(before);
    return 0;
}

int sx_session_ambiguous(SxRunner *r, SxSession *s)
{
    if (r == NULL || s == NULL)
    {
        return -1;
    }
    return sx_kernel_call(r->kernel, ambiguous_call, s, NULL);
}

void sx_session_line_taken(SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    SDL_LockMutex(s->result_lock);
    s->published.in_line = true;
    SDL_UnlockMutex(s->result_lock);
}

void sx_session_line_done(SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    SDL_LockMutex(s->result_lock);
    const uint64_t lines = s->published.lines + 1;
    s->published = s->pending;
    s->published.lines = lines;
    s->published.in_line = false;
    s->mon_log_once = false; /* MON-LOG before a line that started no program */
    memset(&s->pending, 0, sizeof s->pending);
    SDL_UnlockMutex(s->result_lock);
}

void sx_session_result(SxSession *s, SxLineResult *out)
{
    if (out == NULL)
    {
        return;
    }
    if (s == NULL)
    {
        memset(out, 0, sizeof *out);
        return;
    }
    SDL_LockMutex(s->result_lock);
    *out = s->published;
    SDL_UnlockMutex(s->result_lock);
}

void sx_session_abort(SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    SDL_SetAtomicInt(&s->abort, 1); /* before the number is read: program_known looks at it */
    SDL_LockMutex(s->result_lock);
    const uint32_t number = s->caller.owner;
    SDL_UnlockMutex(s->result_lock);
    if (number == 0 || sx_program_stop(s->runner->subsystems, number) != 0)
    {
        sx_console_wake(s->con); /* no program: a wait of the shell's own */
    }
}

/* ---- the run ---- */

typedef struct
{
    SxSession *s;
    char user[MON_USER_NAME_MAX];
    unsigned terminal;
} WhoJob;

/* On the kernel thread: the session's user and its terminal's number in SINTRAN III. */
static int who_call(void *arg)
{
    WhoJob *j = arg;
    (void)snprintf(j->user, sizeof j->user, "%s", j->s->mon->user);
    j->terminal = j->s->on_terminal ? j->s->mon->terminal_no : 0;
    return 0;
}

typedef struct
{
    SxSession *s;
    const char *text;
} TadSayJob;

/* On the kernel thread: text to a TAD session's console (the link), as tad.c writes it. */
static int tad_say_call(void *arg)
{
    const TadSayJob *j = arg;
    const ConsoleIO *io = j->s->mon->console;
    MonSession *before = mon_session_serve(j->s->mon);
    for (const char *c = j->text; *c != 0; c++)
    {
        io->write_char(io->context, (unsigned char)*c);
    }
    (void)mon_session_serve(before);
    return 0;
}

static void program_say(void *host, const char *text)
{
    SxSession *s = host;
    if (s->tad)
    {
        TadSayJob j = {s, text};
        (void)sx_kernel_call(s->runner->kernel, tad_say_call, &j, NULL);
        return;
    }
    (void)sx_console_write(s->con, text, strlen(text));
}

/* A program waiting for a key waits on its own thread in the console (S6, nd100x 772fd42 /
 * nd500x 6db7648): wake it, so the run library sees the stop flag now. A wait for time only
 * (mon_wait_time: 267B, a 104B with no console wait) ends early only when ndmonlib's waits are
 * woken (mon_wait.h, ndmonlib 0c71a82; PLAN D8). */
static void program_wake(void *host)
{
    SxSession *s = host;
    sx_console_wake(s->con);
    mon_wait_wake();
}

static bool program_reads(void *host)
{
    SxSession *s = host;
    return SDL_GetAtomicInt(&s->reading) != 0;
}

/* Note the program the session runs, before it runs; NULL: none any more. */
static void program_known(void *host, SxProgram *p)
{
    SxSession *s = host;
    SDL_LockMutex(s->result_lock);
    memset(&s->caller, 0, sizeof s->caller);
    SDL_SetAtomicInt(&s->nd100_p, 0); /* a new program, or none: its P is not known yet */
    if (p != NULL)
    {
        s->caller.w = sx_procs_win(p->procs);
        s->caller.owner = p->number;
        s->caller.sub = sx_subsystems_for(s->runner->subsystems, p->path, NULL);
        s->caller.stop = &p->stop;
        s->caller.line = (s->room != NULL);
        p->room = s->room;
        p->room_ctx = s->room_ctx;
        if (SDL_GetAtomicInt(&s->abort) != 0)
        {
            /* aborted before its number was known */
            __atomic_store_n(&p->stop, 1, __ATOMIC_RELEASE);
        }
    }
    SDL_UnlockMutex(s->result_lock);
}

/* ---- the monitor-call log of a run (ndmonlib mon_call_log.h) ---- */

typedef struct
{
    SxRunner *r;
    SxSession *s;
    const char *path;    /* the program file */
    const char *args;    /* its command line */
    const char *machine; /* the subsystem's name: ND-100, ND-500, .snx, native */
    uint16_t terminal;
    const char *end;     /* close: how the run ended */
} MonLogJob;

/* ndmonlib's sink: the text of one call into the session's open log file. */
static void mon_log_write(void *host, const char *text, size_t n)
{
    FILE *f = host;
    (void)fwrite(text, 1, n, f);
    (void)fflush(f); /* the log is read while the program runs (MCP mon_log) */
}

/* On the kernel thread: <root>/MON-LOG/<PROGRAM>-<date>-<time>-T<terminal>-<n>.LOG, a header,
 * and the session's log on. -1 when the folder or the file cannot be made (the run goes on
 * without a log; the reason is printed in the window). */
static int mon_log_open_call(void *arg)
{
    MonLogJob *j = arg;
    char folder[600];
    (void)snprintf(folder, sizeof folder, "%s/MON-LOG", j->r->root);
    if (sx_mkdir(folder, 0755) != 0 && errno != EEXIST)
    {
        return -1;
    }
    const char *base = sx_path_base(j->path); /* '\' too on Windows (sx_host.h) */
    char name[64];
    size_t n = 0;
    for (; base[n] != '\0' && base[n] != '.' && n + 1 < sizeof name; n++)
    {
        name[n] = (char)SDL_toupper((unsigned char)base[n]);
    }
    name[n] = '\0';
    const time_t now = time(NULL);
    struct tm tm;
    (void)localtime_r(&now, &tm);
    char file[1024];
    (void)snprintf(file, sizeof file, "%s/%s-%04d%02d%02d-%02d%02d%02d-T%u-%u.LOG", folder, name,
                   tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                   (unsigned)j->terminal, (unsigned)++j->r->mon_log_runs);
    FILE *f = fopen(file, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fprintf(f,
                  "sintranx monitor-call log\nprogram  %s\ncommand  %s\nmachine  %s\nuser     %s\n"
                  "terminal %u\nstarted  %04d-%02d-%02d %02d:%02d:%02d\nnumbers  octal\n\n",
                  j->path, j->args, j->machine, j->s->mon->user, (unsigned)j->terminal,
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    (void)fflush(f);
    if (mon_call_log_on(j->s->mon, j->machine, mon_log_write, f) != 0)
    {
        (void)fclose(f);
        return -1;
    }
    j->s->mon_log_file = f;
    SDL_LockMutex(j->s->result_lock);
    (void)snprintf(j->s->mon_log_path, sizeof j->s->mon_log_path, "%s", file);
    SDL_UnlockMutex(j->s->result_lock);
    return 0;
}

/* On the kernel thread: the log off, the end written, the file closed. */
static int mon_log_close_call(void *arg)
{
    MonLogJob *j = arg;
    mon_call_log_off(j->s->mon);
    if (j->s->mon_log_file != NULL)
    {
        (void)fprintf(j->s->mon_log_file, "\nended    %s\n", j->end);
        (void)fclose(j->s->mon_log_file);
        j->s->mon_log_file = NULL;
    }
    return 0;
}

void sx_runner_set_mon_log(SxRunner *r, bool all)
{
    if (r != NULL)
    {
        SDL_SetAtomicInt(&r->mon_log_all, all ? 1 : 0);
        sx_nd100_rt_set_mon_log(all); /* RT programs, started by RT and not by a terminal */
    }
}

void sx_session_set_mon_log(SxSession *s, bool on)
{
    if (s != NULL)
    {
        SDL_LockMutex(s->result_lock);
        s->mon_log_on = on;
        SDL_UnlockMutex(s->result_lock);
    }
}

void sx_session_mon_log_next(SxSession *s)
{
    if (s != NULL)
    {
        SDL_LockMutex(s->result_lock);
        s->mon_log_once = true;
        SDL_UnlockMutex(s->result_lock);
    }
}

int sx_session_mon_log_path(SxSession *s, char *out, size_t n)
{
    if (s == NULL || out == NULL || n == 0)
    {
        return -1;
    }
    SDL_LockMutex(s->result_lock);
    const int rc = (s->mon_log_path[0] != '\0') ? 0 : -1;
    (void)snprintf(out, n, "%s", s->mon_log_path);
    SDL_UnlockMutex(s->result_lock);
    return rc;
}

static int start_and_wait_plain(SxRunner *r, SxSession *s, const char *path, const char *args,
                                 const MonReentrant *sub, char *msg, size_t msgn, const WhoJob *j);

/* Start the program and wait for its end; with a call log when one is asked for. */
static int start_and_wait(SxRunner *r, SxSession *s, const char *path, const char *args,
                          const MonReentrant *reent, char *msg, size_t msgn)
{
    WhoJob j = {.s = s};
    if (sx_kernel_call(r->kernel, who_call, &j, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return -1;
    }
    SDL_LockMutex(s->result_lock);
    const bool logged = s->mon_log_on || s->mon_log_once || SDL_GetAtomicInt(&r->mon_log_all) != 0;
    s->mon_log_once = false;
    SDL_UnlockMutex(s->result_lock);
    if (!logged)
    {
        return start_and_wait_plain(r, s, path, args, reent, msg, msgn, &j);
    }
    const bool nd100_own = (reent != NULL) || s->binary_run; /* no file: the ND-100 subsystem */
    const SxSubsystem *sub = nd100_own ? NULL : sx_subsystems_for(r->subsystems, path, NULL);
    MonLogJob lj = {.r = r,
                    .s = s,
                    .path = path,
                    .args = args,
                    .machine = nd100_own ? "ND-100" : ((sub != NULL) ? sub->name : "unknown"),
                    .terminal = j.terminal};
    int opened = -1;
    if (sx_kernel_call(r->kernel, mon_log_open_call, &lj, &opened) != 0 || opened != 0)
    {
        static const char said[] = "MON-LOG: the log file could not be made\r\n";
        (void)sx_console_put_bytes(s->con, (const uint8_t *)said, sizeof said - 1);
    }
    const int rc = start_and_wait_plain(r, s, path, args, reent, msg, msgn, &j);
    if (opened == 0)
    {
        lj.end = (rc == 0) ? "by itself" : msg;
        (void)sx_kernel_call(r->kernel, mon_log_close_call, &lj, NULL);
    }
    return rc;
}

/* On the kernel thread: the program of session s is back at the command processor, so XMSG
 * releases its ports and messages, as SINTRAN III disconnects a user task there (COSMOS
 * Programmer Guide ND-60.164.3 appendix A section 3.1.5). */
static int xmsg_end_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(s->mon);
    mon_xmsg_session_end(s->mon);
    (void)mon_session_serve(before);
    return 0;
}

/* On the kernel thread, when the program of session s has ended: the bytes typed during the program
 * that its terminal input buffer still holds (ndmonlib takes every typed byte into it when it comes
 * in, mon_terminal_input.h) go back in front of the console's keys, so the @ prompt reads them next,
 * in order, as SINTRAN III's next reader does (nd-lang docs/measurements/type-ahead-2026-12-09.md:
 * lines typed during a program ran at the next @). They went in with the even-parity bit
 * (key_as_read), which the shell does not use. A byte the driver echoed when it came in is echoed
 * again by the shell's line editor: not measured on lane 2 for the @ prompt. */
static int typeahead_back_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(s->mon);
    char ahead[MON_TERM_INPUT_TERMINAL];
    const size_t n = mon_console_take_readahead(ahead, sizeof ahead);
    (void)mon_session_serve(before);
    uint8_t bytes[MON_TERM_INPUT_TERMINAL];
    for (size_t i = 0; i < n; i++)
    {
        bytes[i] = (uint8_t)ahead[i] & 0x7Fu;
    }
    return sx_console_unread(s->con, bytes, n);
}

static int start_and_wait_plain(SxRunner *r, SxSession *s, const char *path, const char *args,
                                 const MonReentrant *reent, char *msg, size_t msgn, const WhoJob *wj)
{
    const WhoJob j = *wj;
    const SxProgramWhere where = {.mon = s->mon,
                                  .user = j.user,
                                  .session = s->login,
                                  .terminal = j.terminal,
                                  .waits = true,
                                  .say = program_say,
                                  .wake = program_wake,
                                  .reads = program_reads,
                                  .known = program_known,
                                  .host = s,
                                  .reentrant = (reent != NULL),
                                  .reentrant_segment = (reent != NULL) ? reent->segment : 0u,
                                  .reentrant_start = (reent != NULL) ? (uint16_t)reent->start : 0u,
                                  .binary = s->binary_run,
                                  .binary_start = s->binary_start};
    const uint32_t number = sx_program_start(r->subsystems, &where, path, args, msg, msgn);
    if (number == 0)
    {
        return -1;
    }
    const SxProgramEnd end = sx_program_wait(r->subsystems, number, msg, msgn);
    const int rc = (end == SX_END_ENDED) ? 0 : ((end == SX_END_USER_BREAK) ? -2 : -1);
    /* Back to the command processor: XMSG disconnects the program (ndmonlib mon_xmsg.h). */
    (void)sx_kernel_call(r->kernel, xmsg_end_call, s, NULL);
    if (!s->tad)
    {
        /* A TAD has no window queue: what the program left unread stays in ndmonlib's buffer. */
        (void)sx_kernel_call(r->kernel, typeahead_back_call, s, NULL);
    }
    return rc;
}

static int run_one(SxRunner *r, SxSession *s, const char *path, const char *args,
                   const MonReentrant *reent, char *msg, size_t msgn)
{
    if (r == NULL || s == NULL || path == NULL || msg == NULL || msgn == 0)
    {
        return -1;
    }
    msg[0] = '\0';
    SDL_SetAtomicInt(&s->abort, 0);
    sx_console_set_bytes_only(s->con, true);
    const int rc = start_and_wait(r, s, path, (args != NULL) ? args : "", reent, msg, msgn);
    sx_console_set_bytes_only(s->con, false);
    SDL_LockMutex(s->result_lock);
    s->pending.ran_program = true;
    s->pending.program_ok = (rc == 0);
    (void)snprintf(s->pending.text, sizeof s->pending.text, "%s", (rc == 0) ? "" : msg);
    SDL_UnlockMutex(s->result_lock);
    return rc;
}

int sx_run_program(SxRunner *r, SxSession *s, const char *path, const char *args, char *msg,
                   size_t msgn)
{
    int rc = run_one(r, s, path, args, NULL, msg, msgn);
    /* A program that started another through 70B has ended (ndmonlib mon_end_program, rc 0):
     * the other runs now on this terminal, as SINTRAN III ran CC-COM-100 after CC-100-A
     * (mon_command_line_nd100). What the terminal shows between the two was not measured;
     * nothing is printed. */
    for (;;)
    {
        char next[sizeof s->next_path];
        char next_args[sizeof s->next_args];
        bool pending = false;
        if (s != NULL)
        {
            SDL_LockMutex(s->result_lock);
            pending = s->next_pending;
            s->next_pending = false;
            (void)snprintf(next, sizeof next, "%s", s->next_path);
            (void)snprintf(next_args, sizeof next_args, "%s", s->next_args);
            SDL_UnlockMutex(s->result_lock);
        }
        if (!pending || rc != 0)
        {
            return rc;
        }
        rc = run_one(r, s, next, next_args, NULL, msg, msgn);
    }
}

int sx_run_subsystem(SxRunner *r, SxSession *s, const char *args, char *msg, size_t msgn)
{
    if (s == NULL || s->found.name[0] == '\0')
    {
        if (msg != NULL && msgn != 0)
        {
            (void)snprintf(msg, msgn, "no reentrant subsystem was found on this terminal");
        }
        return -1;
    }
    const MonReentrant found = s->found;
    return run_one(r, s, found.name, args, &found, msg, msgn);
}

typedef struct
{
    SxSession *s;
    int (*fn)(void *arg);
    void *arg;
} ServedJob;

static int served_call(void *arg)
{
    ServedJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = j->fn(j->arg);
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_kernel_call(SxRunner *r, SxSession *s, int (*fn)(void *arg), void *arg,
                           int *result)
{
    if (r == NULL || s == NULL || fn == NULL)
    {
        return -1;
    }
    ServedJob j = {s, fn, arg};
    return sx_kernel_call(r->kernel, served_call, &j, result);
}

/* On the kernel thread, the session served: the type of its own terminal (device 1). */
static int set_terminal_type_call(void *arg)
{
    const int32_t *type = arg;
    mon_set_terminal_type(1u, *type);
    return 0;
}

/* On the kernel thread, the session served: its own terminal's type word. */
static int terminal_type_call(void *arg)
{
    *(int32_t *)arg = (int32_t)mon_get_terminal_type(1u);
    return 0;
}

int sx_session_terminal_type(SxRunner *r, SxSession *s, int32_t *type)
{
    if (r == NULL || s == NULL || type == NULL)
    {
        return -1;
    }
    int rc = -1;
    return (sx_session_kernel_call(r, s, terminal_type_call, type, &rc) == 0 && rc == 0) ? 0 : -1;
}

/* On the kernel thread, the session served: is the byte a user break on the own terminal. */
static int escape_break_call(void *arg)
{
    const int *key = arg;
    return mon_is_escape_break(1u, (uint8_t)*key) ? 1 : 0;
}

int sx_session_escape_break(SxRunner *r, SxSession *s, int key)
{
    if (r == NULL || s == NULL || key < 0 || key > 0377)
    {
        return -1;
    }
    int rc = -1;
    return (sx_session_kernel_call(r, s, escape_break_call, &key, &rc) == 0) ? rc : -1;
}

/* On the kernel thread, the session served: take ndmonlib's report (mon_error_report_take). */
typedef struct
{
    char *out;
    size_t outn;
    bool to_console1; /* the session is not terminal 1: the report goes to terminal 1's output */
} MonReportTake;

static int mon_report_take_call(void *arg)
{
    MonReportTake *t = arg;
    const size_t n = mon_error_report_take(t->out, t->outn);
    if (n == 0u)
    {
        return -1;
    }
    if (t->to_console1)
    {
        /* The error device is terminal 1, the console, whichever terminal the program ran on: lane 2 printed only
         * the text on a program's own terminal 39 and the block, with BAK02.10B, on the console (probe QERB;
         * new-planc docs/measurements/test-system-layout-2026-12-13.md, question 41). The owner's answer to
         * question 41 (2026-12-22): the console window shows it. Terminal 1's output goes to the session on
         * terminal 1, or to the console window's kept screen when none has it (sx_runner_terminal_output); on
         * this thread, the kernel thread, as that function wants. When lane 2 prints it on the console (at once,
         * or after the console's next @) was measured only for a program on terminal 1. */
        sx_runner_terminal_output(NULL, SX_CONSOLE_TERMINAL, (const uint8_t *)t->out, n);
        t->out[0] = '\0';
        return -1;
    }
    return 0;
}

/* A session on terminal 1: the console (sx_session_create_console), or a window that took terminal 1 because no
 * console was set (create() then takes the first free terminal, 1; the desktop with one terminal). Terminal 1 is
 * the error device, so both show its text (the owner's answer to question 41, "a console window"). */
static bool on_terminal1(const SxSession *s)
{
    return s->on_terminal && (s->terminal_want == SX_CONSOLE_TERMINAL ||
                              (s->mon != NULL && s->mon->terminal_no == SX_CONSOLE_TERMINAL));
}

int sx_session_take_mon_report(SxRunner *r, SxSession *s, char *out, size_t outn)
{
    if (r == NULL || s == NULL || out == NULL || outn == 0u)
    {
        return -1;
    }
    /* Three cases. A session on terminal 1 (on_terminal1: the console, or a window that took terminal 1): the shell
     * prints the report in its window. A session on another terminal: the report is written to terminal 1 there
     * (mon_report_take_call) and nothing is given back for its own window. A session with no terminal: printed
     * nowhere, as before (BUGS S75). */
    const bool console = on_terminal1(s);
    const bool other = s->on_terminal && !console && s->mon != NULL;
    MonReportTake t = {out, outn, other};
    int rc = -1;
    if (sx_session_kernel_call(r, s, mon_report_take_call, &t, &rc) != 0 || rc != 0 || !console)
    {
        out[0] = '\0';
        return -1;
    }
    return 0;
}

int sx_session_error_report(const SxSession *s, const char *msg, char *out, size_t outn)
{
    if (s == NULL || msg == NULL || out == NULL || outn == 0u || !on_terminal1(s))
    {
        return -1;
    }
    /* The ERROR line the run library prints for SINTRAN III's error 24:
     * "  ERROR 24 AT <octal>; PRIVILEGED INSTRUCTION" or "...; ILLEGAL INSTRUCTION", and the
     * error device's code and text lane 2 printed for each on terminal 1 (privileged: nd-lang
     * docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md; illegal:
     * error-device-report-faults-lane2-2026-12-11.md). The run libraries print no other fault
     * line today. */
    static const struct
    {
        const char *tail;
        const char *code;
        const char *text;
    } FAULTS[] = {
        {"; PRIVILEGED INSTRUCTION", "15B:44B", "Privileged instruction"},
        {"; ILLEGAL INSTRUCTION", "15B:42B", "Illegal instruction"},
    };
    static const char LEAD[] = "ERROR 24 AT";
    const char *at = strstr(msg, LEAD);
    if (at == NULL)
    {
        return -1;
    }
    char *end = NULL;
    const unsigned long address = strtoul(at + sizeof LEAD - 1u, &end, 8);
    if (end == at + sizeof LEAD - 1u)
    {
        return -1;
    }
    size_t f = 0u;
    while (f < sizeof FAULTS / sizeof FAULTS[0] && strncmp(end, FAULTS[f].tail, strlen(FAULTS[f].tail)) != 0)
    {
        f++;
    }
    if (f == sizeof FAULTS / sizeof FAULTS[0])
    {
        return -1;
    }
    struct tm d;
    if (mon_date_host_to_sintran(mon_clock_now(), &d) == NULL)
    {
        return -1;
    }
    /* "15B:44B" and "BAK01" as lane 2 printed them for a program on terminal 1 (LANE2 logged in
     * there); what they are for programs on other terminals is not measured. */
    (void)snprintf(out, outn,
                   "\r\nERROR   * %s * %04d-%02d-%02d %02d:%02d:%02d * BAK01.%loB\r\n"
                   "          SINTRAN III Runtime System\r\n"
                   "          %s\r\n",
                   FAULTS[f].code, d.tm_year + 1900, d.tm_mon + 1, d.tm_mday, d.tm_hour, d.tm_min,
                   d.tm_sec, address, FAULTS[f].text);
    return 0;
}

int sx_session_set_terminal_type(SxRunner *r, SxSession *s, int32_t type)
{
    int32_t t = type;
    return sx_session_kernel_call(r, s, set_terminal_type_call, &t, NULL);
}

int sx_session_set_window_type(SxRunner *r, SxSession *s)
{
    return sx_session_set_terminal_type(r, s, SX_WINDOW_TERMINAL_TYPE);
}

typedef struct
{
    SxSession *s;
    const char *text;
} WriteJob;

/* On the kernel thread: the text into the session's MODE job, if one runs. */
static int write_text_call(void *arg)
{
    const WriteJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    int rc = 0;
    ConsoleIO *job = mon_mode_running() ? mon_mode_console() : NULL;
    if (job != NULL && job->write_char != NULL)
    {
        for (const unsigned char *p = (const unsigned char *)j->text; *p != '\0'; p++)
        {
            job->write_char(job->context, *p);
        }
        rc = 1;
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_write_text(SxRunner *r, SxSession *s, const char *text)
{
    if (r == NULL || s == NULL || text == NULL)
    {
        return -1;
    }
    WriteJob j = {s, text};
    int rc = -1;
    if (sx_kernel_call(r->kernel, write_text_call, &j, &rc) != 0)
    {
        return -1;
    }
    return rc;
}

typedef struct
{
    SxSession *s;
    const char *line;   /* begin: the line */
    const char *answer; /* answer: the answer; NULL drops the question */
    bool begin;
    MonCommandStep *step;
} LineJob;

/* On the kernel thread, in the call that carried out LOAD-BINARY, PLACE-BINARY or GOTO-USER: the
 * words go into the session's ND-100 memory and the start is noted, before another terminal's
 * command can change ndmonlib's MonBinary (it is valid until the next command). */
static void binary_take(SxSession *s)
{
    const MonBinary *b = mon_command_binary();
    s->binary_done = true;
    s->binary_go = false;
    s->binary_why[0] = '\0';
    if (b == NULL)
    {
        return; /* nothing to place or start */
    }
    if (b->place && sx_nd100_session_place(s->mon, b->address, b->words, b->count, s->binary_why,
                                           sizeof s->binary_why) != 0)
    {
        return;
    }
    s->binary_go = b->start;
    s->binary_start = b->start_address;
}

int sx_session_binary(SxSession *s, bool *start, uint16_t *address, char *why, size_t whyn)
{
    if (s == NULL || !s->binary_done)
    {
        (void)snprintf(why, whyn, "the last line gave no binary work");
        return -1;
    }
    (void)snprintf(why, whyn, "%s", s->binary_why);
    *start = s->binary_go;
    *address = s->binary_start;
    return (s->binary_why[0] != '\0') ? -1 : 0;
}

int sx_run_binary(SxRunner *r, SxSession *s, const char *name, uint16_t address, char *msg,
                  size_t msgn)
{
    if (s == NULL)
    {
        return -1;
    }
    s->binary_run = true;
    s->binary_start = address;
    const int rc = run_one(r, s, name, "", NULL, msg, msgn);
    s->binary_run = false;
    return rc;
}

typedef struct
{
    SxSession *s;
    const char *path;
    char *why;
    size_t whyn;
} FoundBpunJob;

/* On the kernel thread: LOAD-BINARY's reading of the found file, and the words into the session's
 * memory in the same call, as line_call does for LOAD-BINARY itself. */
static int found_bpun_call(void *arg)
{
    FoundBpunJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    j->s->binary_done = false;
    const int rc = mon_command_load_binary_path(j->path, j->why, j->whyn);
    if (rc == MON_COMMAND_BINARY)
    {
        binary_take(j->s);
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_found_bpun(SxRunner *r, SxSession *s, const char *path, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (r == NULL || s == NULL || path == NULL)
    {
        (void)snprintf(why, whyn, "no SINTRAN session for this terminal");
        return -1;
    }
    FoundBpunJob j = {s, path, why, whyn};
    int rc = -1;
    if (sx_kernel_call(r->kernel, found_bpun_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread did not take the call");
        return -1;
    }
    if (rc == MON_COMMAND_BINARY)
    {
        return 1;
    }
    if (rc == MON_COMMAND_DONE)
    {
        return 0;
    }
    /* Not started, stopped by name (a FIFO named as a :BPUN, a form not measured): the line's result
     * says so, as for a program whose load was refused (run_one), so the MCP run tool reports it. */
    SDL_LockMutex(s->result_lock);
    s->pending.ran_program = true;
    s->pending.program_ok = false;
    (void)snprintf(s->pending.text, sizeof s->pending.text, "%s", why);
    SDL_UnlockMutex(s->result_lock);
    return -1;
}

/* A password check runs here too: ndmonlib's records are the kernel thread's, and the check is
 * one step of the same command (mon_command_line.h). */
static int line_call(void *arg)
{
    LineJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    int rc = MON_COMMAND_DONE;
    if (j->begin)
    {
        /* sintranx's own commands (own_commands.h): ndmonlib looks at them only when the name
         * fits no SINTRAN III command */
        rc = mon_command_begin(j->line, g_sx_own_commands, g_sx_own_command_count, j->step);
    }
    else if (j->answer != NULL)
    {
        rc = mon_command_answer(j->answer, j->step);
    }
    else
    {
        mon_command_cancel();
    }
    while (rc == MON_COMMAND_CHECK)
    {
        mon_command_password_work(j->step->job);
        rc = mon_command_answer(NULL, j->step);
    }
    j->s->binary_done = false;
    if (rc == MON_COMMAND_BINARY)
    {
        binary_take(j->s);
    }
    (void)mon_session_serve(before);
    return rc;
}

static int line_step(SxRunner *r, LineJob *j)
{
    if (j->step == NULL)
    {
        return MON_COMMAND_NOT_SUPPORTED;
    }
    if (r == NULL || j->s == NULL)
    {
        memset(j->step, 0, sizeof *j->step);
        (void)snprintf(j->step->why, sizeof j->step->why, "no SINTRAN session for this terminal");
        return MON_COMMAND_NOT_SUPPORTED;
    }
    int rc = MON_COMMAND_NOT_SUPPORTED;
    if (sx_kernel_call(r->kernel, line_call, j, &rc) != 0)
    {
        (void)snprintf(j->step->why, sizeof j->step->why,
                       "the kernel thread did not take the call");
        return MON_COMMAND_NOT_SUPPORTED;
    }
    /* ABORT of an RT program returns when the program has ended (nd100.h) */
    sx_nd100_rt_wait_aborted();
    return rc;
}

int sx_session_line_begin(SxRunner *r, SxSession *s, const char *line, MonCommandStep *step)
{
    LineJob j = {s, (line != NULL) ? line : "", NULL, true, step};
    return line_step(r, &j);
}

int sx_session_line_answer(SxRunner *r, SxSession *s, const char *answer, MonCommandStep *step)
{
    LineJob j = {s, NULL, answer, false, step};
    return line_step(r, &j);
}

/* A job on another system's files (MON_COMMAND_REMOTE): one question to ndmonlib on the kernel
 * thread whether it has ended; the end's lines are printed there. */
typedef struct
{
    SxSession *s;
    MonCommandStep *step;
} RemoteJob;

static int remote_poll_call(void *arg)
{
    RemoteJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = mon_command_remote_poll(j->step);
    (void)mon_session_serve(before);
    return rc;
}

static int remote_cancel_call(void *arg)
{
    RemoteJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    mon_command_cancel();
    (void)mon_session_serve(before);
    return 0;
}

int sx_session_line_remote_wait(SxRunner *r, SxSession *s, MonCommandStep *step,
                                bool (*gone)(void *ctx), void *gone_ctx)
{
    if (step == NULL)
    {
        return MON_COMMAND_NOT_SUPPORTED;
    }
    if (r == NULL || s == NULL)
    {
        (void)snprintf(step->why, sizeof step->why, "no SINTRAN session for this terminal");
        return MON_COMMAND_NOT_SUPPORTED;
    }
    RemoteJob j = {s, step};
    for (;;)
    {
        /* the count before the question: a wake between the question and the wait is not lost */
        const uint64_t seen = sx_kernel_news_count(r->kernel);
        int rc = MON_COMMAND_NOT_SUPPORTED;
        if (sx_kernel_call(r->kernel, remote_poll_call, &j, &rc) != 0)
        {
            (void)snprintf(step->why, sizeof step->why, "the kernel thread did not take the call");
            return MON_COMMAND_NOT_SUPPORTED;
        }
        if (rc != MON_COMMAND_REMOTE)
        {
            return rc;
        }
        if (gone != NULL && gone(gone_ctx))
        {
            (void)sx_kernel_call(r->kernel, remote_cancel_call, &j, NULL);
            return SX_REMOTE_GONE;
        }
        /* At most 20 ms, one SINTRAN III basic time unit, so a closed window is seen soon; the
         * job's end wakes it at once (ndmonlib MonFaClientHost.wake, net/xlink.c fa_wake). */
        (void)sx_kernel_wait_news(r->kernel, seen, 20u);
    }
}

/* HOLD's wait is over (MON_COMMAND_WAIT): ndmonlib prints what SINTRAN III prints after it. */
typedef struct
{
    SxSession *s;
    bool escaped;
    MonCommandStep *step;
} WaitEndJob;

static int wait_end_call(void *arg)
{
    WaitEndJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = mon_command_wait_end(j->escaped, j->step);
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_line_wait_end(SxRunner *r, SxSession *s, bool escaped, MonCommandStep *step)
{
    if (step == NULL)
    {
        return MON_COMMAND_NOT_SUPPORTED;
    }
    if (r == NULL || s == NULL)
    {
        (void)snprintf(step->why, sizeof step->why, "no SINTRAN session for this terminal");
        return MON_COMMAND_NOT_SUPPORTED;
    }
    WaitEndJob j = {s, escaped, step};
    int rc = MON_COMMAND_NOT_SUPPORTED;
    if (sx_kernel_call(r->kernel, wait_end_call, &j, &rc) != 0)
    {
        (void)snprintf(step->why, sizeof step->why, "the kernel thread did not take the call");
        return MON_COMMAND_NOT_SUPPORTED;
    }
    return rc;
}

static int mode_end_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(s->mon);
    mon_mode_end();
    /* The job around it, if any, or the window again (mon_mode.h). */
    s->mon->console = mon_mode_running() ? mon_mode_console() : &s->io;
    (void)mon_session_serve(before);
    return 0;
}

void sx_session_mode_end(SxRunner *r, SxSession *s)
{
    if (r != NULL && s != NULL)
    {
        (void)sx_kernel_call(r->kernel, mode_end_call, s, NULL);
    }
}

typedef struct
{
    SxSession *s;
    char *line;
    size_t max;
    char *why;
    size_t why_max;
    const char *prompt; /* question: the prompt; NULL: the next line */
    char *answer;       /* question: mon_mode_question's copy */
} ModeJob;

/* The job's console is put in again before every line: the line, its questions and the program it
 * starts read from the job's file and write to its output (mon_mode.h). */
static int mode_call(void *arg)
{
    ModeJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    int rc = MON_MODE_STOP;
    ConsoleIO *job = mon_mode_console();
    if (job == NULL)
    {
        (void)snprintf(j->why, j->why_max, "no memory for the job");
    }
    else
    {
        j->s->mon->console = job;
        if (j->prompt != NULL)
        {
            j->answer = mon_mode_question(j->prompt);
            rc = MON_MODE_RUN;
        }
        else
        {
            rc = (int)mon_mode_next(j->line, j->max, j->why, j->why_max);
        }
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_mode_next(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                         size_t why_max)
{
    if (line == NULL || max == 0 || why == NULL || why_max == 0)
    {
        return MON_MODE_STOP;
    }
    line[0] = '\0';
    why[0] = '\0';
    ModeJob j = {s, line, max, why, why_max, NULL, NULL};
    int rc = MON_MODE_STOP;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, mode_call, &j, &rc) != 0)
    {
        (void)snprintf(why, why_max, "the kernel thread did not take the call");
        return MON_MODE_STOP;
    }
    return rc;
}

typedef struct
{
    SxSession *s;
    const char *line; /* NULL: end the loader */
    char *why;
    size_t why_max;
} LoaderJob;

/* On the kernel thread: the line to ndmonlib's RT LOADER of the session (mon_rt_loader.h). */
static int loader_call(void *arg)
{
    LoaderJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    int rc = MON_RT_LOADER_EXIT;
    if (j->line == NULL)
    {
        mon_rt_loader_session_gone(j->s->mon);
    }
    else
    {
        rc = (int)mon_rt_loader_line(j->line, j->why, j->why_max);
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_loader_line(SxRunner *r, SxSession *s, const char *line, char *why, size_t why_max)
{
    if (why == NULL || why_max == 0)
    {
        return MON_RT_LOADER_STOP;
    }
    why[0] = '\0';
    LoaderJob j = {s, (line != NULL) ? line : "", why, why_max};
    int rc = MON_RT_LOADER_STOP;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, loader_call, &j, &rc) != 0)
    {
        (void)snprintf(why, why_max, "the kernel thread did not take the call");
        return MON_RT_LOADER_STOP;
    }
    return rc;
}

void sx_session_loader_end(SxRunner *r, SxSession *s)
{
    if (r != NULL && s != NULL)
    {
        LoaderJob j = {s, NULL, NULL, 0};
        (void)sx_kernel_call(r->kernel, loader_call, &j, NULL);
    }
}

typedef struct
{
    SxSession *s;
    char *line;
    size_t max;
    char *why;
    size_t why_max;
} ModeProgramJob;

/* On the kernel thread: the job's next line for the program it runs (mon_mode_program_line), with
 * the job's console put in, as mode_call does. */
static int mode_program_call(void *arg)
{
    ModeProgramJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    int rc = -1;
    ConsoleIO *job = mon_mode_console();
    if (job == NULL)
    {
        (void)snprintf(j->why, j->why_max, "no memory for the job");
    }
    else
    {
        j->s->mon->console = job;
        rc = mon_mode_program_line(j->line, j->max, j->why, j->why_max);
    }
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_mode_program_line(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                                 size_t why_max)
{
    if (line == NULL || max == 0 || why == NULL || why_max == 0)
    {
        return -1;
    }
    line[0] = '\0';
    why[0] = '\0';
    ModeProgramJob j = {s, line, max, why, why_max};
    int rc = -1;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, mode_program_call, &j, &rc) != 0)
    {
        (void)snprintf(why, why_max, "the kernel thread did not take the call");
        return -1;
    }
    return rc;
}

static int mode_running_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(s->mon);
    const int running = mon_mode_running() ? 1 : 0;
    (void)mon_session_serve(before);
    return running;
}

typedef struct
{
    SxSession *s;
    char *line;
    size_t max;
    char *why;
    size_t why_max;
} TerminationJob;

static int termination_call(void *arg)
{
    TerminationJob *j = arg;
    MonSession *before = mon_session_serve(j->s->mon);
    const int rc = mon_mode_termination_next(j->line, j->max, j->why, j->why_max);
    (void)mon_session_serve(before);
    return rc;
}

int sx_session_termination_next(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                                size_t why_max)
{
    if (line == NULL || max == 0 || why == NULL || why_max == 0)
    {
        return 0;
    }
    line[0] = '\0';
    why[0] = '\0';
    TerminationJob j = {s, line, max, why, why_max};
    int rc = 0;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, termination_call, &j, &rc) != 0)
    {
        return 0;
    }
    return rc;
}

bool sx_session_mode_running(SxRunner *r, SxSession *s)
{
    int running = 0;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, mode_running_call, s, &running) != 0)
    {
        return false;
    }
    return running != 0;
}

char *sx_session_mode_question(SxRunner *r, SxSession *s, const char *prompt)
{
    char why[8];
    ModeJob j = {s, NULL, 0, why, sizeof why, (prompt != NULL) ? prompt : "", NULL};
    int rc = MON_MODE_STOP;
    if (r == NULL || s == NULL || sx_kernel_call(r->kernel, mode_call, &j, &rc) != 0)
    {
        return NULL;
    }
    return j.answer;
}

struct MonLineEdit *sx_session_line_edit(SxSession *s)
{
    return (s != NULL) ? &s->mon->line_edit : NULL;
}

const char *sx_session_user(const SxSession *s)
{
    return (s != NULL) ? s->user : NULL;
}
