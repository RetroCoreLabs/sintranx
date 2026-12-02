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

#include "mon_command.h"
#include "mon_config.h"
#include "mon_file_table.h"
#include "mon_session.h"
#include "mon_terminal_state.h"
#include "mon175.h"
#include "nd100_run.h"
#include "nd500_run.h"
#include "subsys.h"

/* A terminal's session. */
struct SxSession
{
    MonSession mon;      /* ndmonlib's record; used on the kernel thread only */
    ConsoleIO io;        /* the window as ndmonlib's console */
    SxConsole *con;
    SxRunner *runner;    /* the runner that made it (its start user) */
    size_t peek_seen;    /* keys waiting at the last peek_waiting (wait_for_new_input) */
    volatile int abort;  /* sx_session_abort */
    SxMon175Caller caller; /* the program running; owner 0: none. Under result_lock */

    /* The line results (sx_session_line_done / sx_session_result), under result_lock: the
     * shell's thread writes them, the MCP server's threads read them. */
    SDL_Mutex *result_lock;
    SxLineResult pending;   /* filled by sx_run_program during the line */
    SxLineResult published; /* the last finished line */
};

/* Who has a machine. Its program runs with no lock held. */
typedef struct
{
    bool taken;
    char program[64];
} Holder;

struct SxRunner
{
    SxKernel *kernel;
    char root[512];
    char user[MON_USER_NAME_MAX]; /* the user every new session starts as (sx_runner_set_user) */
    SxProcTable *procs; /* the records of running programs; NULL: none are made */
    SxSubsystems *subsystems;
    SDL_Mutex *machine_lock;        /* guards both holders */
    SDL_Condition *machine_changed; /* a holder left, or a waiting program is aborted */
    Holder nd100_holder; /* one ND-100 CPU per process: one ND-100 program at a time */
    Holder nd500_holder; /* one ND-500 machine: one ND-500 program at a time */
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

static int io_wait_for_input(void *ctx)
{
    SxSession *s = ctx;
    return sx_console_wait_keys(s->con, 0);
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
    return sx_console_wait_keys(s->con, s->peek_seen);
}

static bool io_is_typed(void *ctx)
{
    (void)ctx;
    return true; /* keys a person presses in the window */
}

/* ---- runner and sessions ---- */

static const SxSubsystem SUBSYS_ND100;
static const SxSubsystem SUBSYS_ND500;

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

static int install_window_call(void *arg)
{
    (void)arg;
    return sx_mon175_install(find_caller);
}

/* The two machines, as `nd100x --shell` and `nd500x --shell` have them, and the window call. */
static int bring_up(SxRunner *r, char *why, size_t whyn)
{
    r->subsystems = sx_subsystems_create(r->kernel);
    if (sx_subsystems_add(r->subsystems, &SUBSYS_ND100, why, whyn) != 0 ||
        sx_subsystems_add(r->subsystems, &SUBSYS_ND500, why, whyn) != 0)
    {
        return -1;
    }
    int res = -1;
    if (sx_kernel_call(r->kernel, install_window_call, NULL, &res) != 0 || res != 0)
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
    /* SYSTEM until a log-in exists (owner, 2026-12-02; src/docs/plan-native-apps.md step 1). */
    (void)snprintf(r->user, sizeof r->user, "SYSTEM");
    r->machine_lock = SDL_CreateMutex();
    r->machine_changed = SDL_CreateCondition();
    if (r->machine_lock == NULL || r->machine_changed == NULL)
    {
        (void)snprintf(why, whyn, "lock: %s", SDL_GetError());
        SDL_free(r);
        return NULL;
    }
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
    SDL_DestroyCondition(r->machine_changed);
    SDL_DestroyMutex(r->machine_lock);
    SDL_free(r);
}

const char *sx_runner_root(const SxRunner *r)
{
    return (r != NULL) ? r->root : ".";
}

typedef struct
{
    SxRunner *r;
    const char *user;
} UserJob;

/* On the kernel thread: 1 when the root's USERS.JSON names the user (mon_config.h). */
static int user_check_call(void *arg)
{
    const UserJob *j = arg;
    unsigned dir_index = 0;
    unsigned user_index = 0;
    return mon_config_get_user_index(j->user, &dir_index, &user_index);
}

int sx_runner_set_user(SxRunner *r, const char *user, char *why, size_t whyn)
{
    if (r == NULL || user == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    if (user[0] == '\0' || strlen(user) >= sizeof r->user)
    {
        (void)snprintf(why, whyn, "user name '%s': empty or too long", user);
        return -1;
    }
    UserJob j = {r, user};
    int res = -1;
    if (sx_kernel_call(r->kernel, user_check_call, &j, &res) != 0 || res != 1)
    {
        (void)snprintf(why, whyn, "user '%s' is not in the root's USERS.JSON", user);
        return -1;
    }
    (void)snprintf(r->user, sizeof r->user, "%s", user);
    return 0;
}

const char *sx_runner_user(const SxRunner *r)
{
    return (r != NULL) ? r->user : "";
}

void sx_runner_set_procs(SxRunner *r, SxProcTable *t)
{
    if (r != NULL)
    {
        r->procs = t;
    }
}

static int session_init_call(void *arg)
{
    SxSession *s = arg;
    mon_session_init(&s->mon);
    s->mon.console = &s->io;
    (void)snprintf(s->mon.user, sizeof s->mon.user, "%s", s->runner->user);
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
    s->runner = r;
    s->result_lock = SDL_CreateMutex();
    if (s->result_lock == NULL)
    {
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
    int res = -1;
    if (sx_kernel_call(r->kernel, session_init_call, s, &res) != 0 || res != 0)
    {
        SDL_DestroyMutex(s->result_lock);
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

/* Note the program the session runs; number 0: none any more. */
static void set_caller(SxSession *s, SxWinService *w, uint32_t number)
{
    SDL_LockMutex(s->result_lock);
    s->caller.w = w;
    s->caller.owner = number;
    s->caller.stop = &s->abort;
    SDL_UnlockMutex(s->result_lock);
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

SxProgKind sx_program_kind(const char *path)
{
    if (path == NULL)
    {
        return SX_PROG_NONE;
    }
    const char *dot = strrchr(path, '.');
    if (dot != NULL && strcasecmp(dot, ".dom") == 0)
    {
        return SX_PROG_ND500;
    }
    return SX_PROG_ND100;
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
    if (s != NULL)
    {
        s->abort = 1;
        /* A program waiting for a key waits on its own thread in the console (S6, nd100x
         * 772fd42 / nd500x 6db7648): wake it, so the run library sees the stop flag now. */
        sx_console_wake(s->con);
        /* And one that waits for its machine. */
        SDL_LockMutex(s->runner->machine_lock);
        SDL_BroadcastCondition(s->runner->machine_changed);
        SDL_UnlockMutex(s->runner->machine_lock);
        /* The same for one that waits in the window call. */
        SDL_LockMutex(s->result_lock);
        if (s->caller.owner != 0)
        {
            sx_win_wake(s->caller.w, s->caller.owner);
        }
        SDL_UnlockMutex(s->result_lock);
    }
}

/* ---- the ND-100 run ---- */

typedef struct
{
    struct MonSession *mon;
    const char *path;
    const char *args;
    Nd100Loaded loaded;
    Nd100LoadResult result;
    char why[512];
} LoadJob;

static int load_call(void *arg)
{
    LoadJob *j = arg;
    MonSession *before = mon_session_serve(j->mon);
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

/* nd100x has one machine in a process (nd100_run.h: its registers, memory and devices are
 * globals), so one place. */
#define ND100_PLACES 1

typedef struct
{
    MonJob jobs[ND100_PLACES];
    Nd100RunResult results[ND100_PLACES];
} Nd100;

static SxClaim nd100_claims(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot != NULL && (strcasecmp(dot, ".prog") == 0 || strcasecmp(dot, ".bpun") == 0))
    {
        return SX_CLAIM_TYPE;
    }
    return SX_CLAIM_OTHER; /* a file named with a type of its own, e.g. QED:SYMB */
}

static void *nd100_bring_up(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    Nd100 *n = SDL_calloc(1, sizeof *n);
    if (n == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    Nd100MachineSettings ms;
    nd100_run_machine_defaults(&ms); /* the machine of `nd100x --shell` */
    if (nd100_run_machine_start(&ms, why, whyn) != 0)
    {
        SDL_free(n);
        return NULL;
    }
    return n;
}

static void nd100_take_down(void *state)
{
    nd100_run_machine_stop();
    SDL_free(state);
}

static SxProgramEnd run_nd100(void *state, SxProgram *p, char *msg, size_t msgn)
{
    Nd100 *n = state;
    LoadJob job;
    memset(&job, 0, sizeof job);
    job.mon = p->mon;
    job.path = p->path;
    job.args = p->args;
    if (sx_kernel_call(p->kernel, load_call, &job, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return SX_END_NOT_LOADED;
    }
    if (job.result == ND100_LOAD_FAILED)
    {
        (void)snprintf(msg, msgn, "%s", job.why);
        return SX_END_NOT_LOADED;
    }
    if (job.result == ND100_LOAD_HELD)
    {
        (void)snprintf(msg, msgn, "%s: a :BPUN that does not start by itself (action %o)",
                       p->path, (unsigned)job.loaded.action);
        return SX_END_NOT_LOADED;
    }
    MonJob *mj = &n->jobs[p->place];
    memset(mj, 0, sizeof *mj);
    mj->kernel = p->kernel;
    mj->glue.session = p->mon;
    mj->glue.collect_stop = 1;
    Nd100RunRequest req;
    memset(&req, 0, sizeof req);
    req.session = p->mon;
    req.stop_flag = p->stop;
    req.mon_handler = mon_handler;
    req.mon_context = mj;
    req.mon_glue = &mj->glue; /* how the run ended is read from the glue our handler uses */
    const Nd100RunEnd end = nd100_run_execute(&req, &n->results[p->place]);
    switch (end)
    {
    case ND100_RUN_ENDED:
        return SX_END_ENDED;
    case ND100_RUN_ABORTED:
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND100_RUN_MON_STOP:
        (void)snprintf(msg, msgn, "%s", mj->glue.stop_text);
        return SX_END_MON_STOP;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)end);
        return SX_END_UNKNOWN;
    }
}

static const SxSubsystem SUBSYS_ND100 = {.name = "ND-100",
                                  .machine = SX_MACHINE_ND100,
                                  .places = ND100_PLACES,
                                  .claims = nd100_claims,
                                  .bring_up = nd100_bring_up,
                                  .take_down = nd100_take_down,
                                  .run = run_nd100};

/* ---- the ND-500 run ---- */

typedef struct
{
    SxKernel *kernel;
    Nd500MonGlue glue;
    Nd500Cpu *cpu;
    const Nd500MonCall *call;
    uint32_t *out_resolved;
    int result;
} Mon500Job;

static int mon500_call(void *arg)
{
    Mon500Job *m = arg;
    m->result = nd500_mon_glue_call(&m->glue, m->cpu, m->call, m->out_resolved);
    return 0;
}

/* The CPU's MON handler, on the terminal thread: the call runs on the kernel thread while the
 * CPU waits here (the glue reads and writes the CPU's memory, which nothing else touches
 * meanwhile). */
static int mon500_handler(void *context, Nd500Cpu *cpu, const Nd500MonCall *call,
                          uint32_t *out_resolved)
{
    Mon500Job *m = context;
    m->cpu = cpu;
    m->call = call;
    m->out_resolved = out_resolved;
    if (sx_kernel_call(m->kernel, mon500_call, m, NULL) != 0)
    {
        (void)snprintf(m->glue.stop_text, sizeof m->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)call->mon_number);
        return 0;
    }
    return m->result;
}

/* nd500_run's own ndmonlib steps (begin, the ESCAPE poll, the input wait, release): on the
 * kernel thread. The input wait blocks it (BUGS.md S6). */
static int mon500_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    int res = -1;
    if (sx_kernel_call((SxKernel *)mon_host, fn, arg, &res) != 0)
    {
        return -1;
    }
    return res;
}

/* The machines made here: one. nd-lang's plan-many-cpus says what more need. */
#define ND500_PLACES 1

/* One machine and what its program needs. */
typedef struct
{
    Nd500Machine machine;
    Nd500Cpu cpu;
    Mon500Job job;
    Nd500RunResult result;
} Place500;

typedef struct
{
    SxKernel *kernel;
    Place500 *places[ND500_PLACES];
} Nd500;

static SxClaim nd500_claims(const char *path)
{
    const char *dot = strrchr(path, '.');
    return (dot != NULL && strcasecmp(dot, ".dom") == 0) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static int nd500_start_call(void *arg)
{
    Place500 *m = arg;
    nd500_run_machine_start(&m->machine, &m->cpu, NULL, 0);
    return 0;
}

static int nd500_stop_call(void *arg)
{
    Place500 *m = arg;
    nd500_run_machine_stop(&m->machine, &m->cpu);
    return 0;
}

static void nd500_take_down(void *state)
{
    Nd500 *n = state;
    for (size_t i = 0; i < ND500_PLACES; i++)
    {
        if (n->places[i] != NULL)
        {
            (void)sx_kernel_call(n->kernel, nd500_stop_call, n->places[i], NULL);
            SDL_free(n->places[i]);
        }
    }
    SDL_free(n);
}

/* The ND-500 machine of `nd500x --shell`, set up on the kernel thread: it gives ndmonlib its
 * services and file table. */
static void *nd500_bring_up(SxKernel *k, char *why, size_t whyn)
{
    Nd500 *n = SDL_calloc(1, sizeof *n);
    if (n == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    n->kernel = k;
    for (size_t i = 0; i < ND500_PLACES; i++)
    {
        Place500 *m = SDL_calloc(1, sizeof *m);
        int res = -1;
        if (m == NULL || sx_kernel_call(k, nd500_start_call, m, &res) != 0 || res != 0)
        {
            SDL_free(m);
            nd500_take_down(n);
            (void)snprintf(why, whyn, "the ND-500 machine did not start");
            return NULL;
        }
        n->places[i] = m;
    }
    return n;
}

static SxProgramEnd run_nd500(void *state, SxProgram *p, char *msg, size_t msgn)
{
    Place500 *m = ((Nd500 *)state)->places[p->place];
    Mon500Job *mj = &m->job;
    memset(mj, 0, sizeof *mj);
    mj->kernel = p->kernel;
    mj->glue.session = p->mon;
    mj->glue.collect_stop = 1;
    Nd500RunRequest req;
    memset(&req, 0, sizeof req);
    req.machine = &m->machine;
    req.cpu = &m->cpu;
    req.args = p->args;
    req.session = p->mon;
    req.console = p->mon->console; /* the session's own, set once when it was made */
    req.stop_flag = p->stop;
    req.mon_handler = mon500_handler;
    req.mon_context = mj;
    req.mon_glue = &mj->glue;
    req.mon_enter = mon500_enter;
    req.mon_host = p->kernel;
    Nd500RunResult *res = &m->result;
    char why[512] = "";
    const Nd500RunEnd end = nd500_run_program(&req, p->path, res, why, sizeof why);
    switch (end)
    {
    case ND500_RUN_ENDED:
        return SX_END_ENDED;
    case ND500_RUN_ABORTED:
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND500_RUN_PLACE_FAILED:
        (void)snprintf(msg, msgn, "%s: %s", p->path, why);
        return SX_END_NOT_LOADED;
    case ND500_RUN_INPUT_ENDED:
        (void)snprintf(msg, msgn, "the program waits for input and none can come");
        return SX_END_MON_STOP;
    default:
        (void)snprintf(msg, msgn, "%s", (res->text[0] != '\0') ? res->text : "the CPU stopped");
        return (end == ND500_RUN_MON_STOP) ? SX_END_MON_STOP
               : (end == ND500_RUN_FAULT)  ? SX_END_FAULT
                                           : SX_END_UNKNOWN;
    }
}

static const SxSubsystem SUBSYS_ND500 = {.name = "ND-500",
                                  .machine = SX_MACHINE_ND500,
                                  .places = ND500_PLACES,
                                  .claims = nd500_claims,
                                  .bring_up = nd500_bring_up,
                                  .take_down = nd500_take_down,
                                  .run = run_nd500};

/* ---- the process record of a run ---- */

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
    j->terminal = j->s->mon.terminal_no;
    return 0;
}

/* Make the record of a program about to run: its number, 0 when refused (msg says why). */
static uint32_t record_start(SxRunner *r, SxSession *s, SxProgKind kind, const char *path,
                             char *msg, size_t msgn)
{
    WhoJob j = {.s = s};
    if (sx_kernel_call(r->kernel, who_call, &j, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return 0;
    }
    const char *slash = strrchr(path, '/');
    const bool nd500 = (kind == SX_PROG_ND500);
    const SxProcStart start = {.name = (slash != NULL) ? slash + 1 : path,
                               .user = j.user,
                               .what = nd500 ? "ND-500 program" : "ND-100 program",
                               .machine = nd500 ? SX_MACHINE_ND500 : SX_MACHINE_ND100,
                               .session = j.terminal,
                               .memory_size = 0};
    const uint32_t number = sx_proc_start(r->procs, &start);
    if (number == 0)
    {
        (void)snprintf(msg, msgn, "%s: no room for another running program", start.name);
    }
    return number;
}

/* Run a program on its machine, with a process record for as long as it runs. The machine's
 * lock is held: a program waiting for the machine does not run yet and has no record. */
static int run_recorded(SxRunner *r, SxSession *s, SxProgKind kind, const char *path,
                        const char *args, char *msg, size_t msgn)
{
    uint32_t number = 0;
    if (r->procs != NULL)
    {
        number = record_start(r, s, kind, path, msg, msgn);
        if (number == 0)
        {
            return -1;
        }
    }
    set_caller(s, sx_procs_win(r->procs), number);
    void *state = NULL;
    const SxSubsystem *sub = sx_subsystems_for(r->subsystems, path, &state);
    SxProgram p = {r->kernel, &s->mon, path, args, &s->abort, 0};
    const int rc = (sub->run(state, &p, msg, msgn) == SX_END_ENDED) ? 0 : -1;
    set_caller(s, NULL, 0);
    if (number != 0)
    {
        (void)sx_proc_end(r->procs, number); /* ended only here, so it is there */
    }
    return rc;
}

/* Take the machine, waiting until it is free; the terminal is told once who has it. Returns
 * false when the session is aborted while waiting. */
static bool take_machine(SxRunner *r, SxSession *s, Holder *h, const char *machine,
                         const char *program)
{
    bool told = false;
    SDL_LockMutex(r->machine_lock);
    while (h->taken && s->abort == 0)
    {
        if (!told)
        {
            char line[256];
            told = true;
            (void)snprintf(line, sizeof line, "%s: waiting for the %s; %s is running on it\r\n",
                           program, machine, h->program);
            (void)sx_console_write(s->con, line, strlen(line));
        }
        SDL_WaitCondition(r->machine_changed, r->machine_lock);
    }
    const bool got = (s->abort == 0);
    if (got)
    {
        h->taken = true;
        (void)snprintf(h->program, sizeof h->program, "%s", program);
    }
    SDL_UnlockMutex(r->machine_lock);
    return got;
}

static void leave_machine(SxRunner *r, Holder *h)
{
    SDL_LockMutex(r->machine_lock);
    h->taken = false;
    SDL_BroadcastCondition(r->machine_changed);
    SDL_UnlockMutex(r->machine_lock);
}

int sx_run_program(SxRunner *r, SxSession *s, SxProgKind kind, const char *path,
                   const char *args, char *msg, size_t msgn)
{
    if (r == NULL || s == NULL || path == NULL || msg == NULL || msgn == 0)
    {
        return -1;
    }
    msg[0] = '\0';
    if (kind != SX_PROG_ND100 && kind != SX_PROG_ND500)
    {
        (void)snprintf(msg, msgn, "%s: not a program", path);
        return -1;
    }
    s->abort = 0;
    sx_console_set_bytes_only(s->con, true);
    int rc = -1;
    Holder *h = (kind == SX_PROG_ND100) ? &r->nd100_holder : &r->nd500_holder;
    const char *slash = strrchr(path, '/');
    if (take_machine(r, s, h, (kind == SX_PROG_ND100) ? "ND-100 machine" : "ND-500 machine",
                     (slash != NULL) ? slash + 1 : path))
    {
        rc = run_recorded(r, s, kind, path, (args != NULL) ? args : "", msg, msgn);
        leave_machine(r, h);
    }
    else
    {
        (void)snprintf(msg, msgn, "aborted");
    }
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
