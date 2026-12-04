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
#include "run.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "mon.h"
#include "mon_command.h"
#include "mon_command_line.h"
#include "mon_config.h"
#include "mon_file_table.h"
#include "mon_mode.h"
#include "mon_password.h"
#include "mon_session.h"
#include "mon_terminal_state.h"
#include "mon175.h"
#include "nd100.h"
#include "native_programs.h"
#include "nd500.h"
#include "snx.h"
#include "program.h"

/* A terminal's session. */
struct SxSession
{
    MonSession mon;      /* ndmonlib's record; used on the kernel thread only */
    ConsoleIO io;        /* the window as ndmonlib's console */
    SxConsole *con;
    SxRunner *runner;    /* the runner that made it */
    bool on_terminal;    /* it has a terminal's number; set when it is made */
    uint32_t login;      /* its log-in session (session.h) */
    char user[MON_USER_NAME_MAX]; /* the user it was logged in as */
    size_t peek_seen;    /* keys waiting at the last peek_waiting (wait_for_new_input) */
    SDL_AtomicInt abort;   /* sx_session_abort during the line */
    SDL_AtomicInt reading; /* its program's thread waits for a key */
    void (*room)(void *ctx, const volatile int *stop); /* sx_session_set_line; NULL: a window */
    void *room_ctx;
    SxMon175Caller caller; /* the program running; owner 0: none. Under result_lock */

    /* The line results (sx_session_line_done / sx_session_result), under result_lock: the
     * shell's thread writes them, the MCP server's threads read them. */
    SDL_Mutex *result_lock;
    SxLineResult pending;   /* filled by sx_run_program during the line */
    SxLineResult published; /* the last finished line */
};

struct SxRunner
{
    SxKernel *kernel;
    char root[512];
    SxProcTable *procs; /* the records of programs */
    SxSubsystems *subsystems;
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

static bool io_is_typed(void *ctx)
{
    (void)ctx;
    return true; /* keys a person presses in the window */
}

/* ---- runner and sessions ---- */

/* The program a session runs (mon175.h), on the kernel thread while the program waits for its
 * call. A session of ours is known by its console. */
static const SxMon175Caller *find_caller(const struct MonSession *mon)
{
    const ConsoleIO *io = (mon != NULL) ? mon->console : NULL;
    if (io == NULL || io->read_char != io_read_char)
    {
        return NULL;
    }
    const SxSession *s = io->context;
    return (s->caller.owner != 0) ? &s->caller : NULL;
}

void sx_runner_terminal_output(void *host, uint16_t terminal_no, const uint8_t *bytes,
                               size_t count)
{
    (void)host;
    if (bytes == NULL)
    {
        return;
    }
    /* Every session on ndmonlib's list is an SxSession here: windows and network lines are
     * made by create() below, and the console session is taken off at the start (core.c). */
    for (MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == terminal_no)
        {
            const SxSession *s = (const SxSession *)((char *)m - offsetof(SxSession, mon));
            (void)sx_console_write(s->con, (const char *)bytes, count); /* takes a lock only */
            return;
        }
    }
    /* No session has the terminal: no window to show the bytes, so they are dropped. */
}

static int install_window_call(void *arg)
{
    mon_set_terminal_output(sx_runner_terminal_output, arg);
    return sx_mon175_install(find_caller);
}

/* The machines, as `nd100x --shell` and `nd500x --shell` have them, the native subsystem, and
 * the window call. */
static int bring_up(SxRunner *r, char *why, size_t whyn)
{
    r->subsystems = sx_subsystems_create(r->kernel);
    if (sx_subsystems_add(r->subsystems, sx_nd100_subsystem(), why, whyn) != 0 ||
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
    sx_subsystems_destroy(r->subsystems);
    SDL_free(r);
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

static int session_init_call(void *arg)
{
    SxSession *s = arg;
    mon_session_init(&s->mon);
    s->mon.console = &s->io;
    if (mon_session_set_user(&s->mon, s->user) != MON_PASSWORD_OK)
    {
        return -1;
    }
    /* A number of its own, so a scratch file of its own (mon_session.h). 1 is ndmonlib's console. */
    return (!s->on_terminal || mon_session_add(&s->mon, 0) != 0) ? 0 : -1;
}

static SxSession *create(SxRunner *r, SxConsole *con, const char *user, uint32_t login,
                         bool on_terminal)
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
    s->login = login;
    (void)snprintf(s->user, sizeof s->user, "%s", user);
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
    s->io.is_typed = io_is_typed;
    /* io_read_char gives typed bytes with the even-parity bit, as lane 2's terminal card does
     * (key_as_read). */
    s->io.even_parity = true;
    /* Keys reach the console's queue on the window's thread, where no ndmonlib call may be made
     * (the kernel thread owns the session's 52B mode), so the capital-letter conversion is made
     * when ndmonlib takes the byte; SINTRAN III makes it when the key is typed (BUGS S26). */
    s->io.converts_when_typed = false;
    int res = -1;
    if (sx_kernel_call(r->kernel, session_init_call, s, &res) != 0 || res != 0)
    {
        sx_login_give(logins, login);
        SDL_DestroyMutex(s->result_lock);
        SDL_free(s);
        return NULL;
    }
    return s;
}

SxSession *sx_session_create(SxRunner *r, SxConsole *con, const char *user, uint32_t login)
{
    return create(r, con, user, login, true);
}

SxSession *sx_session_create_plain(SxRunner *r, SxConsole *con, const char *user, uint32_t login)
{
    return create(r, con, user, login, false);
}

/* What the session holds is given back (files, reservations, its scratch file). The written pages
 * of an ND-500 file mapped as a segment were brought back by the program's own end. */
static int session_end_call(void *arg)
{
    SxSession *s = arg;
    mon_session_end(&s->mon);
    mon_session_remove(&s->mon);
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

void sx_session_destroy(SxRunner *r, SxSession *s)
{
    if (s == NULL)
    {
        return;
    }
    if (r != NULL)
    {
        (void)sx_kernel_call(r->kernel, session_end_call, s, NULL);
        sx_login_give(sx_procs_logins(r->procs), s->login);
    }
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
    MonSession *before = mon_session_serve(&j->s->mon);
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
    MonSession *before = mon_session_serve(&j->s->mon);
    const int rc = mon_command_program(j->line, j->path, j->pathn, &j->args, j->why, j->whyn);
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
    return (rc == MON_COMMAND_DONE) ? 0 : -1;
}

static int ambiguous_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(&s->mon);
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
    (void)snprintf(j->user, sizeof j->user, "%s", j->s->mon.user);
    j->terminal = j->s->on_terminal ? j->s->mon.terminal_no : 0;
    return 0;
}

static void program_say(void *host, const char *text)
{
    SxSession *s = host;
    (void)sx_console_write(s->con, text, strlen(text));
}

/* A program waiting for a key waits on its own thread in the console (S6, nd100x 772fd42 /
 * nd500x 6db7648): wake it, so the run library sees the stop flag now. */
static void program_wake(void *host)
{
    SxSession *s = host;
    sx_console_wake(s->con);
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

/* Start the program and wait for its end. */
static int start_and_wait(SxRunner *r, SxSession *s, const char *path, const char *args,
                          char *msg, size_t msgn)
{
    WhoJob j = {.s = s};
    if (sx_kernel_call(r->kernel, who_call, &j, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return -1;
    }
    const SxProgramWhere where = {.mon = &s->mon,
                                  .user = j.user,
                                  .session = s->login,
                                  .terminal = j.terminal,
                                  .waits = true,
                                  .say = program_say,
                                  .wake = program_wake,
                                  .reads = program_reads,
                                  .known = program_known,
                                  .host = s};
    const uint32_t number = sx_program_start(r->subsystems, &where, path, args, msg, msgn);
    if (number == 0)
    {
        return -1;
    }
    return (sx_program_wait(r->subsystems, number, msg, msgn) == SX_END_ENDED) ? 0 : -1;
}

int sx_run_program(SxRunner *r, SxSession *s, const char *path, const char *args, char *msg,
                   size_t msgn)
{
    if (r == NULL || s == NULL || path == NULL || msg == NULL || msgn == 0)
    {
        return -1;
    }
    msg[0] = '\0';
    SDL_SetAtomicInt(&s->abort, 0);
    sx_console_set_bytes_only(s->con, true);
    const int rc = start_and_wait(r, s, path, (args != NULL) ? args : "", msg, msgn);
    sx_console_set_bytes_only(s->con, false);
    SDL_LockMutex(s->result_lock);
    s->pending.ran_program = true;
    s->pending.program_ok = (rc == 0);
    (void)snprintf(s->pending.text, sizeof s->pending.text, "%s", (rc == 0) ? "" : msg);
    SDL_UnlockMutex(s->result_lock);
    return rc;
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
    MonSession *before = mon_session_serve(&j->s->mon);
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
    MonSession *before = mon_session_serve(&j->s->mon);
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

/* A password check runs here too: ndmonlib's records are the kernel thread's, and the check is
 * one step of the same command (mon_command_line.h). */
static int line_call(void *arg)
{
    LineJob *j = arg;
    MonSession *before = mon_session_serve(&j->s->mon);
    int rc = MON_COMMAND_DONE;
    if (j->begin)
    {
        rc = mon_command_begin(j->line, NULL, 0, j->step);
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

static int mode_end_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(&s->mon);
    mon_mode_end();
    /* The job around it, if any, or the window again (mon_mode.h). */
    s->mon.console = mon_mode_running() ? mon_mode_console() : &s->io;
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
    MonSession *before = mon_session_serve(&j->s->mon);
    int rc = MON_MODE_STOP;
    ConsoleIO *job = mon_mode_console();
    if (job == NULL)
    {
        (void)snprintf(j->why, j->why_max, "no memory for the job");
    }
    else
    {
        j->s->mon.console = job;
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

static int mode_running_call(void *arg)
{
    SxSession *s = arg;
    MonSession *before = mon_session_serve(&s->mon);
    const int running = mon_mode_running() ? 1 : 0;
    (void)mon_session_serve(before);
    return running;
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
