/*
 * nd100.c - the ND-100 subsystem (see nd100.h): nd100x through its run-one-program library.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * What runs where:
 *   - the program's thread: the ND-100 CPU (nd100_run_execute), which stops at each MON;
 *   - the kernel thread: the program's load (nd100_run_load notes the program in the session
 *     being served), the command text for MON 12B, and every MON call (nd100_mon_glue_call).
 *     The session is made the one being served (mon_session_serve), and the program's CPU the one
 *     the thread works with (cpu_bind), around the load; the glue does both around each call.
 *
 * Each run has a CPU of its own (cpu_new), with its own memory, as nd100x is built here with
 * ND100X_CPU_LOCAL. It has no devices: IOX is a privileged instruction and ends the program. No
 * clock pulse reaches it, nor did one before: programs run on level 0 with the interrupt system off.
 */
#include "sx_host.h"
#include "nd100.h"
#include "core.h" /* sx_core_nd100_mmu: the paging system of the machine setting */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "mon_call_log.h"
#include "mon_clock.h"
#include "mon_config.h"
#include "mon_error_text.h"
#include "mon_file_table.h"
#include "mon_rt.h"
#include "mon_session.h"
#include "mon_wait.h"
#include "nd100_run.h"
#include "nd100_window.h"
#include "cpu_types.h" /* gPC: the P register of the CPU bound to this thread */

/* sx_nd100_set_note_p: who is told the program's P register (the runner, for LIST-RT-PROGRAMS) */
static void (*s_note_p)(struct MonSession *m, uint16_t p);

void sx_nd100_set_note_p(void (*fn)(struct MonSession *m, uint16_t p))
{
    s_note_p = fn;
}

static void note_p(struct MonSession *m)
{
    if (s_note_p != NULL)
    {
        s_note_p(m, (uint16_t)gPC);
    }
}
#include "program.h"

typedef struct
{
    Nd100Cpu *cpu;
    struct MonSession *mon;
    const char *path;
    const char *args;
    bool reentrant;             /* a reentrant subsystem: path is its name */
    unsigned reentrant_segment;
    uint16_t reentrant_start;
    bool binary;                /* LOAD-BINARY or GOTO-USER: start at binary_start, no load */
    uint16_t binary_start;
    Nd100Loaded loaded;
    Nd100LoadResult result;
    char why[512];
} LoadJob;

/* A warning SINTRAN III prints with MON 64B while it loads the program, before the program runs
 * (nd100x nd100_run_load, Nd100Loaded.notice). Today one: a :PROG whose header asks for a Bank 2 the
 * file does not hold starts as a 1-bank program with warning 310B (nd100x src/ndlib/load_prog.c,
 * SINTRAN III VSX/500 L resident 013703B-013774B, MON 64B at 013721B). It goes out through ndmonlib's
 * own 64B route, mon_print_error_text (CR LF, ndmonlib's text for the code, CR LF, and the code kept
 * as the last error, as 64B keeps it), so the text is not written a second time here. A notice that
 * is not ndmonlib's 310B text is printed as it is, in the same CR LF frame. On the kernel thread,
 * with the program's session served. */
#define LOAD_NOTICE_310B 0310u
static void print_load_notice(const char *notice)
{
    char text[MON_ERROR_TEXT_MAX];
    if (strcmp(notice, mon_error_text(LOAD_NOTICE_310B, text, sizeof text)) == 0)
    {
        mon_print_error_text(LOAD_NOTICE_310B);
    }
    else
    {
        mon_print_error_line(notice);
    }
}

static int load_call(void *arg)
{
    LoadJob *j = arg;
    if (j->mon != NULL && j->mon->ended)
    {
        /* The session ended before its program was loaded (a TAD link that ended while the
         * program was being started: tad.c MON_TAD_EV_DISCONNECTED ran mon_session_end first). It
         * is refused by name and nothing is opened: mon_session_end has already given the
         * session's files back, so a scratch file opened now (mon_ensure_scratch_file, through
         * nd100_run_load) would stay open for ever (unit tad tad_link_end_at_program_start: on
         * Windows the open SCRATCH03.DATA could not be deleted). On the kernel thread, as the
         * link's end, so the two cannot cross. */
        j->result = ND100_LOAD_FAILED;
        (void)snprintf(j->why, sizeof j->why, "session ended");
        return 0;
    }
    MonSession *before = mon_session_serve(j->mon);
    Nd100Cpu *cpu_before = cpu_bind(j->cpu);
    nd100x_ndmon_set_command_text(j->args);
    if (j->binary)
    {
        /* LOAD-BINARY or GOTO-USER: no load and no reset. The terminal's memory stays as the
         * commands and programs before left it (nd-lang docs/measurements/load-place-goto-2026-12-10.md
         * section 4); only P is set. The other registers stay as the last run left them: what
         * S3CP gives them at 070555B -> 014220B was not measured. mon_program_load (through
         * nd100x_ndmon_program_loaded) is S3CP 014217B, every program start: it writes 144330B,
         * GOTO-USER's default. No file is named for the commands (path is the command's name);
         * a :BPUN the @ prompt found is named by its host path (shell.c, BUGS S98), so its
         * dump carries the file's name as a loaded program's does. */
        j->result = nd100_run_start_at(j->binary_start, j->why, sizeof j->why);
        if (j->result == ND100_LOAD_ARMED)
        {
            nd100x_ndmon_program_loaded((strchr(j->path, '/') != NULL) ? j->path : NULL, j->binary_start);
            j->loaded.start = j->binary_start;
        }
    }
    else
    {
        j->result = j->reentrant
                        ? nd100_run_load_reentrant(j->path, j->reentrant_segment, j->reentrant_start,
                                                   &j->loaded, j->why, sizeof j->why)
                        : nd100_run_load(j->path, false, &j->loaded, j->why, sizeof j->why);
        if (j->result == ND100_LOAD_ARMED && j->loaded.notice[0] != '\0' && j->mon != NULL)
        {
            print_load_notice(j->loaded.notice);
        }
    }
    (void)cpu_bind(cpu_before);
    (void)mon_session_serve(before);
    return 0;
}

typedef struct
{
    SxKernel *kernel;
    Nd100MonGlue glue;
    SxProgram *program;
    uint16_t mon;
    unsigned slices; /* of 5000 instructions, since ESCAPE was looked for */
    bool user_break; /* poll_break ended the run: ESCAPE while it ran, no monitor call */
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
    note_p(m->program->mon); /* LIST-RT-PROGRAMS' P-REG (mon_slicer.h) */
    if (m->program->room != NULL)
    {
        m->program->room(m->program->room_ctx, &m->program->stop);
    }
    if (sx_kernel_call(m->kernel, mon_call, m, NULL) != 0)
    {
        (void)snprintf(m->glue.stop_text, sizeof m->glue.stop_text,
                       "MON %oB: the kernel thread is stopping\n", (unsigned)mon_number);
    }
}

/* nd100_run's own ndmonlib steps (the dump's): on the kernel thread. */
static int mon_enter(void *mon_host, int (*fn)(void *arg), void *arg)
{
    int res = -1;
    return (sx_kernel_call((SxKernel *)mon_host, fn, arg, &res) == 0) ? res : -1;
}

static int poll_break_call(void *arg)
{
    const MonJob *m = arg;
    MonSession *before = mon_session_serve(m->program->mon);
    const int brk = mon_console_poll_user_break();
    if (brk != 0)
    {
        /* The user break ends the program: SINTRAN III closes its files then, the scratch file not, as for a
         * break in a monitor call (ndmonlib BUGS M162). Lane 2, nd-lang probe MPEJ (2026-12-18): OPEN of its
         * own file with T 3, then a JMP to itself; ESCAPE gave USER BREAK AT 17B, and LIST-OPEN-FILES,, at @
         * listed only the scratch file. The context is this call's own: only its session and the ND-100 caller
         * are read; the halt it notes is not used, the run ends through the stop flag below. */
        MonContext ctx;
        memset(&ctx, 0, sizeof ctx);
        ctx.session = m->program->mon;
        ctx.caller_nd100 = 1;
        mon_end_program_user_break(&ctx);
    }
    (void)mon_session_serve(before);
    return brk;
}

/* Between slices, on the terminal thread: a program that asks for no input is ended by ESCAPE
 * too. As often as nd500x's run library looks (16384 instructions), or a little less. */
#define BREAK_SLICES 4u
static void poll_break(void *host)
{
    MonJob *m = host;
    /* between slices of 5000 instructions, on the program's own thread: its P now, for
     * LIST-RT-PROGRAMS (a program that makes no monitor call shows where it runs) */
    note_p(m->program->mon);
    if (++m->slices < BREAK_SLICES)
    {
        return;
    }
    m->slices = 0;
    int brk = 0;
    if (sx_kernel_call(m->kernel, poll_break_call, m, &brk) == 0 && brk != 0)
    {
        m->user_break = true;
        __atomic_store_n(&m->program->stop, 1, __ATOMIC_RELEASE);
    }
}

/* One run. */
typedef struct
{
    Nd100Cpu *cpu;
    LoadJob load;
    MonJob job;
    Nd100RunResult result;
} Run100;

/* A terminal session's ND-100 memory (the section at the end of the ND-100 subsystem below). */
typedef struct Kept
{
    struct MonSession *mon; /* whose */
    Nd100Cpu *cpu;          /* the CPU and its memory */
    bool busy;              /* a program runs on it, or words are being placed */
    struct Kept *next;
} Kept;

static SDL_Mutex *s_kept_lock; /* made by nd100_bring_up; guards s_kept and each Kept.busy */
static Kept *s_kept;

static Kept *kept_take(struct MonSession *mon, char *why, size_t whyn);
static void kept_give(Kept *k);

static SxClaim nd100_claims(void *state, const char *path)
{
    (void)state;
    const char *dot = strrchr(path, '.');
    if (dot != NULL && (strcasecmp(dot, ".prog") == 0 || strcasecmp(dot, ".bpun") == 0))
    {
        return SX_CLAIM_TYPE;
    }
    return SX_CLAIM_OTHER; /* a file named with a type of its own, e.g. QED:SYMB */
}

/* The settings and the instruction table of every CPU, once, before the first is made. */
static void *nd100_bring_up(SxKernel *k, char *why, size_t whyn)
{
    static int up; /* each run makes its own CPU: there is no state */
    (void)k;
    Nd100MachineSettings ms;
    nd100_run_machine_defaults(&ms); /* the machine of `nd100x --shell` */
    /* The CPU and the floating point of the ND-1xx machine setting (SINTRANX/settings/ND100.json), which the
     * core read at its start and gave ndmonlib (core.c nd100_machine_setting): 262B answers from the same
     * values. 100, 110, 120 are the CX models (owner, 2026-12-18). */
    int cpu = 0;
    int fpu = 0;
    mon_config_get_nd100_machine(&cpu, &fpu);
    switch (cpu)
    {
    case 100: ms.cpu_type = ND100CX; break;
    case 110: ms.cpu_type = ND110CX; break;
    case 120: ms.cpu_type = ND120CX; break;
    default:
        (void)snprintf(why, whyn, "ND-100 CPU %d in ndmonlib: not 100, 110 or 120 (SINTRANX/settings/ND100.json)", cpu);
        return NULL;
    }
    ms.fpp_bits = fpu; /* 32 or 48; nd100_run_machine_start refuses any other value, naming it */
    /* The paging system of the same setting ("mmu", core.c nd100_machine_setting, owner 2026-12-21): 1 = MMS1,
     * 2 = MMS2. nd100_run_machine_start refuses any other value, naming it (0: the core has not started). */
    ms.mms_type = sx_core_nd100_mmu();
    if (s_kept_lock == NULL)
    {
        s_kept_lock = SDL_CreateMutex(); /* the terminals' memories (kept_take) */
        if (s_kept_lock == NULL)
        {
            (void)snprintf(why, whyn, "no lock for the terminals' ND-100 memories: %s", SDL_GetError());
            return NULL;
        }
    }
    return (nd100_run_machine_start(&ms, why, whyn) == 0) ? &up : NULL;
}

static void nd100_take_down(void *state)
{
    (void)state;
    /* memories of sessions not ended before the subsystem goes */
    while (s_kept != NULL)
    {
        Kept *k = s_kept;
        s_kept = k->next;
        cpu_free(k->cpu);
        SDL_free(k);
    }
    nd100_run_machine_stop();
}

/* The dump of an ended program (ndmonlib docs/dump-files.md) is named in the host log only:
 * SINTRAN III shows the user no dump (BUGS S75; owner 2026-12-11, PLAN B8). */
static void log_dump(const Nd100RunResult *res)
{
    if (res->dump.name[0] != '\0')
    {
        SDL_Log("sintranx: the ended ND-100 program's dump is %s", res->dump.name);
    }
    else if (res->dump.why[0] != '\0')
    {
        SDL_Log("sintranx: no dump of the ended ND-100 program: %s", res->dump.why);
    }
}

/* How a run ended, and its text for the user. */
static SxProgramEnd tell_end(const Nd100RunResult *res, bool user_break, char *msg, size_t msgn)
{
    switch (res->end)
    {
    case ND100_RUN_ENDED:
        return SX_END_ENDED;
    case ND100_RUN_ABORTED:
        if (user_break)
        {
            /* ESCAPE while the program ran outside a monitor call: SINTRAN III prints the user
             * break with the address it ran at, in the same form as a break in a wait (lane 2,
             * nd-lang probe UBRK: a JMP to itself at 4B gave "USER BREAK AT       4B"). For an
             * abort Nd100RunResult.at is P after the run: the next instruction, here the JMP. */
            (void)snprintf(msg, msgn, "\r\nUSER BREAK AT%8oB\r\n", (unsigned)res->at);
            return SX_END_USER_BREAK;
        }
        (void)snprintf(msg, msgn, "aborted");
        return SX_END_ABORTED;
    case ND100_RUN_INPUT_ENDED:
        (void)snprintf(msg, msgn, "the program waits for input and none can come");
        return SX_END_MON_STOP;
    case ND100_RUN_USER_BREAK:
        /* nd-lang docs/measurements/terminal-settings-program-end-2026-12-07.md: CR LF, the
         * text, the MON's address right-aligned in 8 characters straight after AT, B, CR LF;
         * then the prompt ("USER BREAK AT       1B" for a MON at 1B; "USER BREAK AT      12B",
         * nd100-calling-forms-batch4-2026-12-09.md). */
        (void)snprintf(msg, msgn, "\r\nUSER BREAK AT%8oB\r\n", (unsigned)res->at);
        return SX_END_USER_BREAK;
    case ND100_RUN_WATCHPOINT:
        (void)snprintf(msg, msgn, "%s", res->text);
        return SX_END_UNKNOWN;
    case ND100_RUN_FAULT:
        /* SINTRAN III VSX/500 L prints the fault's ERROR line, then two empty lines and the @;
         * no dump line and no dump file (BUGS S75; nd-lang
         * docs/measurements/bpun-standalone-b3-2026-12-10.md section 4: CR LF, the line, CR LF,
         * CR LF, CR LF, @). The shell gives one of those line ends after the text; the text
         * carries the other. The dump the run library wrote (ndmonlib docs/dump-files.md, a
         * debugging aid kept as it is) is named in the host log only, not on the terminal. */
        log_dump(res);
        (void)snprintf(msg, msgn, "%s\n", res->text);
        return SX_END_FAULT;
    case ND100_RUN_MON_STOP:
        log_dump(res);
        (void)snprintf(msg, msgn, "%s", res->text);
        return SX_END_MON_STOP;
    default:
        (void)snprintf(msg, msgn, "the run ended in an unknown way (%d)", (int)res->end);
        return SX_END_UNKNOWN;
    }
}

/* Load the program into the run's CPU. False: not loaded; msg says why. */
static bool load_program(Run100 *m, const SxProgram *p, char *msg, size_t msgn)
{
    LoadJob *job = &m->load;
    job->cpu = m->cpu;
    job->mon = p->mon;
    job->path = p->path;
    job->args = p->args;
    job->reentrant = p->reentrant;
    job->reentrant_segment = p->reentrant_segment;
    job->reentrant_start = p->reentrant_start;
    job->binary = p->binary;
    job->binary_start = p->binary_start;
    if (sx_kernel_call(p->kernel, load_call, job, NULL) != 0)
    {
        (void)snprintf(msg, msgn, "the kernel thread is stopping");
        return false;
    }
    if (job->result == ND100_LOAD_FAILED)
    {
        (void)snprintf(msg, msgn, "%s", job->why);
        return false;
    }
    if (job->result == ND100_LOAD_HELD)
    {
        /* The file's own name, never the host path (house rule; BUGS S75 for nd100x's texts). */
        (void)snprintf(msg, msgn, "%s: a :BPUN that does not start by itself (action %o)",
                       sx_path_base(p->path), (unsigned)job->loaded.action);
        return false;
    }
    return true;
}

static SxProgramEnd execute(Run100 *m, SxProgram *p, char *msg, size_t msgn)
{
    MonJob *mj = &m->job;
    mj->kernel = p->kernel;
    mj->program = p;
    mj->glue.session = p->mon;
    mj->glue.collect_stop = 1;
    mj->user_break = false;
    Nd100RunRequest req;
    memset(&req, 0, sizeof req);
    req.cpu = m->cpu;
    req.session = p->mon;
    req.stop_flag = &p->stop;
    req.tick = poll_break;
    req.host = mj;
    req.mon_handler = mon_handler;
    req.mon_context = mj;
    req.mon_glue = &mj->glue; /* how the run ended is read from the glue our handler uses */
    req.mon_enter = mon_enter; /* the dump's steps */
    req.mon_host = p->kernel;
    (void)nd100_run_execute(&req, &m->result);
    return tell_end(&m->result, mj->user_break, msg, msgn);
}

static SxProgramEnd run_nd100(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    Run100 *m = SDL_calloc(1, sizeof *m);
    if (m == NULL)
    {
        (void)snprintf(msg, msgn, "no memory for an ND-100 CPU");
        return SX_END_NOT_LOADED;
    }
    /* A program of a terminal session runs in that terminal's ND-100 memory, kept between commands
     * and programs (kept_take); one without a session gets a CPU for this run only. */
    Kept *kept = NULL;
    if (p->mon != NULL)
    {
        kept = kept_take(p->mon, msg, msgn);
        m->cpu = (kept != NULL) ? kept->cpu : NULL;
    }
    else
    {
        m->cpu = cpu_new(msg, msgn);
    }
    SxProgramEnd end = SX_END_NOT_LOADED;
    if (m->cpu != NULL && load_program(m, p, msg, msgn))
    {
        end = execute(m, p, msg, msgn);
    }
    if (kept != NULL)
    {
        kept_give(kept);
    }
    else if (p->mon == NULL)
    {
        cpu_free(m->cpu);
    }
    SDL_free(m);
    return end;
}

/* ---- The terminal's ND-100 memory (nd100.h sx_nd100_session_place) --------------------------
 * nd-lang docs/measurements/load-place-goto-2026-12-10.md section 4, lane 2: the memory a terminal's
 * background programs run in is kept between commands (after LOAD-BINARY LBP, GOTO-USER 100 still ran
 * LBA's words; LOAD-BINARY LBS ran LBP's words), and after LOGOUT and a new log-in it is not what the
 * user left. Here each session that has run an ND-100 program, or placed words, owns one CPU with its
 * memory until the session ends (sx_nd100_session_forget, at LOGOUT or when the window closes). */

/* A new terminal memory (nd100_run_load_empty): memory 0 and page tables 1 and 2 as a :BPUN gets
 * them, so the words of a :BPUN block land at their own addresses. What a terminal's memory holds
 * before the first program of a log-in was not measured (lane 2 always had one run before: section 3
 * of the measurement). */
static Nd100Cpu *kept_new_cpu(char *why, size_t whyn)
{
    Nd100Cpu *cpu = cpu_new(why, whyn);
    if (cpu == NULL)
    {
        return NULL;
    }
    Nd100Cpu *before = cpu_bind(cpu);
    const Nd100LoadResult lr = nd100_run_load_empty(why, whyn);
    (void)cpu_bind(before);
    if (lr == ND100_LOAD_FAILED)
    {
        cpu_free(cpu);
        return NULL;
    }
    return cpu;
}

static Kept *kept_take(struct MonSession *mon, char *why, size_t whyn)
{
    SDL_LockMutex(s_kept_lock);
    Kept *k = s_kept;
    while (k != NULL && k->mon != mon)
    {
        k = k->next;
    }
    if (k != NULL && k->busy)
    {
        SDL_UnlockMutex(s_kept_lock);
        (void)snprintf(why, whyn, "the terminal's ND-100 memory is in use by another program");
        return NULL;
    }
    if (k == NULL)
    {
        k = SDL_calloc(1, sizeof *k);
        if (k == NULL)
        {
            SDL_UnlockMutex(s_kept_lock);
            (void)snprintf(why, whyn, "no memory for the terminal's ND-100 CPU");
            return NULL;
        }
        k->cpu = kept_new_cpu(why, whyn);
        if (k->cpu == NULL)
        {
            SDL_UnlockMutex(s_kept_lock);
            SDL_free(k);
            return NULL;
        }
        k->mon = mon;
        k->next = s_kept;
        s_kept = k;
    }
    k->busy = true;
    SDL_UnlockMutex(s_kept_lock);
    return k;
}

static void kept_give(Kept *k)
{
    SDL_LockMutex(s_kept_lock);
    k->busy = false;
    SDL_UnlockMutex(s_kept_lock);
}

int sx_nd100_session_place(struct MonSession *mon, uint16_t address, const uint16_t *words,
                           uint32_t count, char *why, size_t whyn)
{
    if (mon == NULL || (words == NULL && count != 0u))
    {
        (void)snprintf(why, whyn, "no session or no words");
        return -1;
    }
    Kept *k = kept_take(mon, why, whyn);
    if (k == NULL)
    {
        return -1;
    }
    /* nd100_run_place: through page table 1, as LODX (002406B) writes the block; a block past
     * 177777B is refused there (S3CP's CHKAD 015435B answer for one was not measured) */
    Nd100Cpu *before = cpu_bind(k->cpu);
    const int rc = nd100_run_place(address, words, count, why, whyn);
    (void)cpu_bind(before);
    kept_give(k);
    return rc;
}

void sx_nd100_session_forget(struct MonSession *mon)
{
    if (s_kept_lock == NULL)
    {
        return;
    }
    SDL_LockMutex(s_kept_lock);
    Kept *gone = NULL;
    for (Kept **at = &s_kept; *at != NULL; at = &(*at)->next)
    {
        if ((*at)->mon == mon)
        {
            gone = *at;
            *at = gone->next;
            break;
        }
    }
    SDL_UnlockMutex(s_kept_lock);
    if (gone != NULL)
    {
        /* the session's programs have ended before its end (run.h sx_session_destroy), so nothing
         * runs on it */
        cpu_free(gone->cpu);
        SDL_free(gone);
    }
}

/* SxSubsystem.stop: the window call's wait, and ndmonlib's waits for time (104B, 267B: mon_wait_time
 * ends early only when woken; mon_wait.h, sintranx PLAN D8). sx_program_stop has set the stop flag. */
static void stop_run(SxProgram *p)
{
    sx_program_wake_window(p);
    mon_wait_wake();
}

static const SxSubsystem SUBSYSTEM = {.name = "ND-100",
                                      .engine = "nd100x",
                                      .machine = SX_MACHINE_ND100,
                                      .places = SX_ND100_MACHINES,
                                      .claims = nd100_claims,
                                      .bring_up = nd100_bring_up,
                                      .take_down = nd100_take_down,
                                      .run = run_nd100,
                                      .stop = stop_run,
                                      .window_memory = sx_nd100_window_memory};

const SxSubsystem *sx_nd100_subsystem(void)
{
    return &SUBSYSTEM;
}

/* ---- RT programs (nd100.h) ---------------------------------------------------------------- */

#define RT_LINE_MAX 512
#define RT_WORDS    0x10000u /* an RT image: 64K words at their addresses (nd100_run.h) */

/* One RT program while it runs. Made on the kernel thread by rt_start; its thread runs it; freed
 * by rt_release when its record is ended. */
typedef struct RtJob
{
    MonSession mon;           /* its session: no terminal, rt_program set */
    ConsoleIO io;             /* its device-1 output (rt_put) */
    MonRtProgram *prog;       /* ndmonlib's RT description; touched on the kernel thread only */
    int repeat;               /* MonRtHost.woken: start it again after its end; kernel thread only */
    uint16_t restart_p;       /* the start address for that, read on the kernel thread */
    uint16_t *words;          /* a copy of the segment's words: RELEASE-SEGMENT may free them */
    uint16_t *words2;         /* a copy of segment two's words, as words; NULL when it has none */
    Nd100RtImage img;
    uint32_t number;          /* its program number (sx_program_start) */
    char line[RT_LINE_MAX];   /* the output line not ended yet, for the log */
    size_t line_n;
    char log_path[1024];      /* host path of (SYSTEM)NAME:SLOG */
    Nd100Cpu *cpu;
    Run100 run;
    uint16_t regs[8];         /* at its end */
    char ended_text[512];     /* why it ended, for the log; "" when by itself */
    uint16_t outside_pgs;     /* it ended on a page fault outside its segments: the page status register then
                               * (nd100_run.h Nd100RunResult.fault_pgs); 0 when not (rt_end_call's report) */
    uint16_t outside_at;      /* with outside_pgs: the faulting instruction */
    FILE *call_log;           /* the monitor-call log of this run (sx_nd100_rt_set_mon_log); NULL none */
} RtJob;

typedef struct
{
    SxSubsystems *ss;
    void (*out)(void *host, uint16_t terminal_no, const uint8_t *bytes, size_t count);
    RtJob *pending;                      /* rt_start -> rt_prepare, on the kernel thread */
    RtJob *jobs[MON_RT_PROGRAMS_MAX];    /* the running ones; kernel thread only */
    SDL_Mutex *lock;                     /* guards aborted, aborted_n */
    SDL_Condition *ended;                /* an aborted program has ended (rt_end_call) */
    uint32_t aborted[MON_RT_PROGRAMS_MAX]; /* program numbers ABORT asked to end, not ended yet */
    size_t aborted_n;
    SDL_AtomicInt call_log_all; /* sx_nd100_rt_set_mon_log: every RT run gets a monitor-call log */
    uint32_t call_log_runs;     /* call logs opened (part of the file name); kernel thread only */
} RtHost;

static RtHost s_rt; /* one SINTRAN core in the process (core.c), so one RT host */

/* A line of the log, with the mark the owner asked for. Kernel thread. Host file I/O here is
 * sintranx's own (the log is not a file the program opened). */
static void rt_log(const RtJob *j, const char *mark, const char *text, size_t n)
{
    if (j->log_path[0] == '\0')
    {
        return;
    }
    /* "ab": the same bytes on every host. In text mode Windows writes CR LF for each LF, so the
     * file in the SINTRAN root differed from the Linux and macOS one (BUGS S101, rt_programs). */
    FILE *f = fopen(j->log_path, "ab");
    if (f == NULL)
    {
        return;
    }
    (void)fprintf(f, "%s%.*s\n", mark, (int)n, text);
    (void)fclose(f);
}

#define RT_LOG_MARK "[sintranx: copy of console output] "
#define RT_END_MARK "[sintranx] "

/* Device-1 output of an RT program: to the console (terminal 1), as lane 2 measured (DEV1A,
 * DEV1B); each line also to the log. ndmonlib calls it on the kernel thread, only while somebody
 * is logged in on the console (2B stops by name otherwise, ndmonlib BUGS M75). */
static void rt_put(void *context, int ch)
{
    RtJob *j = context;
    const uint8_t b = (uint8_t)ch;
    if (s_rt.out != NULL)
    {
        s_rt.out(NULL, 1u, &b, 1u);
    }
    const uint8_t c = b & 0177u;
    if (c == '\n')
    {
        size_t n = j->line_n;
        if (n > 0 && j->line[n - 1] == '\r')
        {
            n--;
        }
        rt_log(j, RT_LOG_MARK, j->line, n);
        j->line_n = 0;
    }
    else if (j->line_n < sizeof j->line)
    {
        j->line[j->line_n++] = (char)c;
    }
}

void sx_nd100_rt_set_mon_log(bool on)
{
    SDL_SetAtomicInt(&s_rt.call_log_all, on ? 1 : 0);
}

/* nd100x's own record of the machine (the process-wide model, FPP and paging system that nd100_run_machine_start
 * set). */
void sx_nd100_machine(int *cpu, int *fpu, int *mmu)
{
    *mmu = (g_mms_type == MMS1) ? 1 : 2;
    *cpu = (g_current_cpu_type == ND100CX) ? 100 : (g_current_cpu_type == ND110CX) ? 110 : (g_current_cpu_type == ND120CX) ? 120 : 0;
    *fpu = (g_current_fpp_type == FPP32) ? 32 : 48;
}

/* ndmonlib's sink: the text of one call into the run's log file. */
static void rt_call_log_write(void *host, const char *text, size_t n)
{
    FILE *f = host;
    (void)fwrite(text, 1, n, f);
    (void)fflush(f); /* read while the program runs */
}

/* On the kernel thread, in rt_start: the monitor-call log of this run, the same file and header
 * run.c writes for a program typed at a terminal, with RT in the name and "terminal none" since
 * an RT program has no terminal. Host file I/O here is sintranx's own log, not a file the program
 * opened. A file that cannot be made leaves the run without a log; the end line says so. */
static void rt_call_log_open(RtJob *j, const char *root)
{
    if (SDL_GetAtomicInt(&s_rt.call_log_all) == 0)
    {
        return;
    }
    char folder[600];
    (void)snprintf(folder, sizeof folder, "%s/MON-LOG", root);
    if (sx_mkdir(folder, 0755) != 0 && errno != EEXIST)
    {
        rt_log(j, RT_END_MARK, "MON-LOG: the folder could not be made", 37);
        return;
    }
    const time_t now = time(NULL);
    struct tm tm;
    (void)localtime_r(&now, &tm);
    char file[1024];
    (void)snprintf(file, sizeof file, "%s/%s-%04d%02d%02d-%02d%02d%02d-RT-%u.LOG", folder,
                   j->prog->name, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                   tm.tm_min, tm.tm_sec, (unsigned)++s_rt.call_log_runs);
    FILE *f = fopen(file, "w");
    if (f == NULL)
    {
        rt_log(j, RT_END_MARK, "MON-LOG: the log file could not be made", 39);
        return;
    }
    (void)fprintf(f,
                  "sintranx monitor-call log\nprogram  %s\ncommand  RT %s\nmachine  ND-100\n"
                  "user     RT\nterminal none (RT program)\n"
                  "started  %04d-%02d-%02d %02d:%02d:%02d\nnumbers  octal\n\n",
                  j->prog->name, j->prog->name, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec);
    (void)fflush(f);
    if (mon_call_log_on(&j->mon, "ND-100", rt_call_log_write, f) != 0)
    {
        (void)fclose(f);
        return;
    }
    j->call_log = f;
}

/* On the kernel thread, at the run's end: the log off, how it ended, the file closed. */
static void rt_call_log_close(RtJob *j)
{
    if (j->call_log == NULL)
    {
        return;
    }
    mon_call_log_off(&j->mon);
    (void)fprintf(j->call_log, "\nended    %s\n",
                  (j->ended_text[0] != '\0') ? j->ended_text : "by itself");
    (void)fclose(j->call_log);
    j->call_log = NULL;
}

/* The slot of p's job; p NULL: a free slot. -1 when none. */
static int rt_slot(const MonRtProgram *p)
{
    for (int i = 0; i < MON_RT_PROGRAMS_MAX; i++)
    {
        if ((p == NULL) ? (s_rt.jobs[i] == NULL) : (s_rt.jobs[i] != NULL && s_rt.jobs[i]->prog == p))
        {
            return i;
        }
    }
    return -1;
}

/* MonRtHost.start, on the kernel thread (inside RT). */
static int rt_start(void *context, MonRtProgram *p, char *why, size_t why_max)
{
    (void)context;
    const MonRtSegment *seg = mon_rt_segment(p->actual.segment1);
    int slot = rt_slot(NULL);
    if (seg == NULL || seg->image.words == NULL || slot < 0 || s_rt.ss == NULL)
    {
        (void)snprintf(why, why_max, "RT %s: %s", p->name,
                       (s_rt.ss == NULL) ? "sintranx has no registry for RT programs"
                       : (slot < 0)      ? "too many RT programs run at once in sintranx"
                                         : "its segment holds no words");
        return -1;
    }
    RtJob *j = SDL_calloc(1, sizeof *j);
    uint16_t *words = SDL_malloc(RT_WORDS * sizeof *words);
    if (j == NULL || words == NULL)
    {
        SDL_free(j);
        SDL_free(words);
        (void)snprintf(why, why_max, "RT %s: no memory in sintranx", p->name);
        return -1;
    }
    /* One segment holding READ-PROGFILE's two banks (ndmonlib MonRtSegment.upper), NPIT 2 and APIT 1, as UEXPS on
     * lane 2 (nd-lang docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md run UE3): the segment's pages 100B-137B,
     * the second bank, are page table 2's pages from 0, and UEXPS started at 0 ran the second bank's words. So the
     * second bank goes in the normal page table and the first bank in the alternative one, mapped as two segments.
     * ndmonlib's RT start lets no other page tables through with a second bank. */
    const bool banks = p->actual.segment2 == 0u && seg->upper.loaded && seg->upper.words != NULL;
    memcpy(words, banks ? seg->upper.words : seg->image.words, RT_WORDS * sizeof *words);
    j->words = words;
    if (banks)
    {
        uint16_t *words2 = SDL_malloc(RT_WORDS * sizeof *words2);
        if (words2 == NULL)
        {
            SDL_free(j);
            SDL_free(words);
            (void)snprintf(why, why_max, "RT %s: no memory in sintranx", p->name);
            return -1;
        }
        memcpy(words2, seg->image.words, RT_WORDS * sizeof *words2);
        j->words2 = words2;
        j->img.words2 = words2;
        j->img.low2 = seg->image.low;
        j->img.high2 = seg->image.high;
        j->img.npit = p->actual.npit;
        j->img.apit = p->actual.apit;
        j->img.fetch_only1 = seg->read_fetch_only != 0;
    }
    else if (p->actual.segment2 != 0u)
    {
        /* A second segment: its words in the alternative page table (nd100_run.h Nd100RtImage.words2).
         * Lane 2's DSDS (nd-lang docs/measurements/test-content-lane2-2026-12-17.md sections 4 and 8):
         * segment one in NPIT 2, segment two in APIT 1, segment one fetch-only (RF). */
        const MonRtSegment *seg2 = mon_rt_segment(p->actual.segment2);
        const char *bad = (seg2 == NULL || seg2->image.words == NULL) ? "its segment two holds no words" : NULL;
        uint16_t *words2 = (bad == NULL) ? SDL_malloc(RT_WORDS * sizeof *words2) : NULL;
        if (words2 == NULL)
        {
            SDL_free(j);
            SDL_free(words);
            (void)snprintf(why, why_max, "RT %s: %s", p->name, (bad != NULL) ? bad : "no memory in sintranx");
            return -1;
        }
        memcpy(words2, seg2->image.words, RT_WORDS * sizeof *words2);
        j->words2 = words2;
        j->img.words2 = words2;
        j->img.low2 = seg2->image.low;
        j->img.high2 = seg2->image.high;
        j->img.npit = p->actual.npit;
        j->img.apit = p->actual.apit;
        j->img.fetch_only1 = seg->read_fetch_only != 0;
    }
    j->img.words = words;
    j->img.low = banks ? seg->upper.low : seg->image.low;
    j->img.high = banks ? seg->upper.high : seg->image.high;
    j->img.ring = p->actual.ring;
    memcpy(j->img.regs, p->regs, sizeof j->img.regs);
    j->prog = p;
    mon_session_init(&j->mon);
    j->mon.rt_program = p;
    j->io.write_char = rt_put;
    j->io.context = j;
    j->mon.console = &j->io;
    const char *root = mon_config_get_sintran_root();
    (void)snprintf(j->log_path, sizeof j->log_path, "%s/SYSTEM/%s.SLOG", (root != NULL) ? root : ".",
                   p->name);
    char path[MON_RT_NAME_MAX + 8];
    (void)snprintf(path, sizeof path, SX_ND100_RT_PATH "%s", p->name);
    /* sintranx's label for the task list; which user SINTRAN III gives an RT program on the list
     * was not measured. */
    const SxProgramWhere where = {.mon = &j->mon, .user = "RT", .session = 0, .terminal = 0};
    rt_call_log_open(j, (root != NULL) ? root : ".");
    s_rt.pending = j;
    j->number = sx_program_start(s_rt.ss, &where, path, "", why, why_max);
    s_rt.pending = NULL;
    if (j->number == 0)
    {
        (void)snprintf(j->ended_text, sizeof j->ended_text, "not started: %.400s", why);
        rt_call_log_close(j);
        SDL_free(words);
        SDL_free(j->words2);
        SDL_free(j);
        return -1;
    }
    s_rt.jobs[slot] = j;
    return 0;
}

/* MonRtHost.abort, on the kernel thread: its stop flag; the thread ends and calls mon_rt_ended. */
static void rt_abort(void *context, MonRtProgram *p)
{
    (void)context;
    const int slot = rt_slot(p);
    if (slot >= 0)
    {
        const uint32_t number = s_rt.jobs[slot]->number;
        SDL_LockMutex(s_rt.lock);
        if (s_rt.aborted_n < SDL_arraysize(s_rt.aborted))
        {
            s_rt.aborted[s_rt.aborted_n++] = number;
        }
        SDL_UnlockMutex(s_rt.lock);
        (void)sx_program_stop(s_rt.ss, number);
    }
}

/* MonRtHost.woken, on the kernel thread: a message reached a port whose wake-up bit running program
 * p set. SINTRAN III starts it again after its end (REPEAT; nd-lang probe MONYJ,
 * docs/measurements/xmsg-rt-xfprv-xfwak-2026-12-06.md): rt_run does that (rt_repeat_call). */
static void rt_woken(void *context, MonRtProgram *p)
{
    (void)context;
    const int slot = rt_slot(p);
    if (slot >= 0)
    {
        s_rt.jobs[slot]->repeat = 1;
    }
}

/* On the kernel thread, after a run ended by itself: 1 when it is to start again (REPEAT), which
 * clears the mark (ndmonlib's and ours) and notes the start address; 0 when not. */
static int rt_repeat_call(void *arg)
{
    RtJob *j = arg;
    if (!j->repeat)
    {
        return 0;
    }
    /* The end of this run closes the program's XMSG ports before it starts again (nd-lang probe
     * MONYN on lane 2: the second start's XFSND from the port the first start opened gave XEIPN;
     * docs/measurements/xmsg-background-wake-2026-12-06.md there). */
    mon_rt_run_ended(j->prog);
    j->repeat = 0;
    j->prog->repeat = 0;
    j->restart_p = (uint16_t)j->prog->start_address;
    return 1;
}

/* On the kernel thread, at a program's end: takes its number off the aborted list and wakes
 * sx_nd100_rt_wait_aborted. */
static void rt_aborted_done(uint32_t number)
{
    SDL_LockMutex(s_rt.lock);
    for (size_t i = 0; i < s_rt.aborted_n; i++)
    {
        if (s_rt.aborted[i] == number)
        {
            s_rt.aborted_n--;
            s_rt.aborted[i] = s_rt.aborted[s_rt.aborted_n];
            break;
        }
    }
    SDL_BroadcastCondition(s_rt.ended);
    SDL_UnlockMutex(s_rt.lock);
}

void sx_nd100_rt_wait_aborted(void)
{
    if (s_rt.lock == NULL)
    {
        return;
    }
    SDL_LockMutex(s_rt.lock);
    while (s_rt.aborted_n > 0)
    {
        SDL_WaitCondition(s_rt.ended, s_rt.lock);
    }
    SDL_UnlockMutex(s_rt.lock);
}

static SxClaim rt_claims(void *state, const char *path)
{
    (void)state;
    return (strncmp(path, SX_ND100_RT_PATH, sizeof SX_ND100_RT_PATH - 1) == 0) ? SX_CLAIM_TYPE
                                                                               : SX_CLAIM_NO;
}

static void *rt_bring_up(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    return &s_rt; /* the CPUs are made per run; the machine settings by the ND-100 subsystem */
}

static void rt_take_down(void *state)
{
    (void)state;
}

/* On the kernel thread, inside rt_start's sx_program_start. */
static int rt_prepare(void *state, SxProgram *p, char *why, size_t whyn)
{
    RtHost *h = state;
    if (h->pending == NULL)
    {
        (void)snprintf(why, whyn, "%s: an RT program is started by RT only", p->name);
        return -1;
    }
    p->instance = h->pending;
    (void)snprintf(p->name, sizeof p->name, "%s", h->pending->prog->name);
    (void)snprintf(p->what, sizeof p->what, "RT program");
    return 0;
}

static int rt_load_call(void *arg)
{
    RtJob *j = arg;
    MonSession *before = mon_session_serve(&j->mon);
    Nd100Cpu *cpu_before = cpu_bind(j->cpu);
    j->run.load.result = nd100_run_load_rt(&j->img, j->run.load.why, sizeof j->run.load.why);
    (void)cpu_bind(cpu_before);
    (void)mon_session_serve(before);
    return 0;
}

static int rt_end_call(void *arg)
{
    RtJob *j = arg;
    if (j->line_n > 0)
    {
        rt_log(j, RT_LOG_MARK, j->line, j->line_n);
        j->line_n = 0;
    }
    if (j->ended_text[0] != '\0')
    {
        rt_log(j, RT_END_MARK, j->ended_text, strlen(j->ended_text));
    }
    rt_call_log_close(j);
    if (j->outside_pgs != 0u && s_rt.out != NULL)
    {
        /* The error device's report, on the console (terminal 1), as lane 2 printed it for RT UEXPS typed there
         * (nd-lang docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md runs UE1 and UE5): CR LF, then
         * "ERROR   * 15B:16B * <date> * <name>.<P>B", "          SINTRAN III Runtime System",
         * "          Outside segment bounds", "          Page number...........<n>B", each ending CR LF; n is the
         * page status register's bits 9-0 (page table << 6 | page: 277B for page table 2 page 77B). Other
         * terminals and a changed error device are not measured. */
        struct tm d;
        char report[400];
        if (mon_date_host_to_sintran(mon_clock_now(), &d) != NULL)
        {
            const int n = snprintf(report, sizeof report,
                                   "\r\nERROR   * 15B:16B * %04d-%02d-%02d %02d:%02d:%02d * %s.%oB\r\n"
                                   "          SINTRAN III Runtime System\r\n"
                                   "          Outside segment bounds\r\n"
                                   "          Page number...........%oB\r\n",
                                   d.tm_year + 1900, d.tm_mon + 1, d.tm_mday, d.tm_hour, d.tm_min, d.tm_sec,
                                   j->prog->name, (unsigned)j->outside_at, (unsigned)(j->outside_pgs & 01777u));
            if (n > 0 && (size_t)n < sizeof report)
            {
                s_rt.out(NULL, 1u, (const uint8_t *)report, (size_t)n);
            }
        }
    }
    mon_rt_ended(j->prog, j->regs);
    const int slot = rt_slot(j->prog);
    if (slot >= 0)
    {
        s_rt.jobs[slot] = NULL;
    }
    rt_aborted_done(j->number);
    return 0;
}

static SxProgramEnd rt_run(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    RtJob *j = p->instance;
    SxProgramEnd end = SX_END_NOT_LOADED;
    j->cpu = cpu_new(msg, msgn);
    if (j->cpu != NULL)
    {
        j->run.cpu = j->cpu;
        if (sx_kernel_call(p->kernel, rt_load_call, j, NULL) != 0)
        {
            (void)snprintf(msg, msgn, "the kernel thread is stopping");
        }
        else if (j->run.load.result != ND100_LOAD_ARMED)
        {
            (void)snprintf(msg, msgn, "%s", j->run.load.why);
        }
        else
        {
            end = execute(&j->run, p, msg, msgn);
            /* REPEAT (rt_woken): after its own end the program starts again at its start address,
             * its memory and the other registers as this run left them (MONYJ: the letters went on
             * from where they stopped), until it ends without the mark or is aborted. */
            int again = 0;
            while (end == SX_END_ENDED && sx_kernel_call(p->kernel, rt_repeat_call, j, &again) == 0 && again == 1)
            {
                /* ABORT while it ran: a run that reached its MON 0 in the same slice ends as ENDED
                 * (nd100_run looks at the stop flag only while the CPU still runs), so look here */
                if (__atomic_load_n(&p->stop, __ATOMIC_ACQUIRE) != 0)
                {
                    (void)snprintf(msg, msgn, "aborted");
                    end = SX_END_ABORTED;
                    break;
                }
                Nd100Cpu *cpu_before = cpu_bind(j->cpu);
                const Nd100LoadResult lr = nd100_run_restart_rt(j->restart_p, msg, msgn);
                (void)cpu_bind(cpu_before);
                if (lr != ND100_LOAD_ARMED)
                {
                    end = SX_END_NOT_LOADED;
                    break;
                }
                end = execute(&j->run, p, msg, msgn);
            }
        }
        Nd100Cpu *before = cpu_bind(j->cpu);
        nd100_run_registers(j->regs);
        (void)cpu_bind(before);
        /* A page fault on a page its segments do not hold: SINTRAN III's level 14 routine takes it as "Outside
         * segment bounds" and the RT program ends with P at the faulting instruction (it decrements P to restart
         * it; lane 2, UEXPS: report 47326B, LIST-RT-DESCRIPTION P 047326; nd-lang
         * docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md). The run library maps every page of the
         * segments, so a page fault is always outside them. */
        if (end == SX_END_FAULT && j->run.result.end == ND100_RUN_FAULT && j->run.result.fault_pgs != 0u)
        {
            j->outside_pgs = j->run.result.fault_pgs;
            j->outside_at = j->run.result.at;
            j->regs[0] = j->run.result.at;
        }
    }
    if (end != SX_END_ENDED)
    {
        (void)snprintf(j->ended_text, sizeof j->ended_text, "%s ended: %.400s", j->prog->name, msg);
    }
    (void)sx_kernel_call(p->kernel, rt_end_call, j, NULL);
    cpu_free(j->cpu);
    j->cpu = NULL;
    return end;
}

/* SxSubsystem.not_run: ABORT (or a stop) came before the RT program's thread had its place, so
 * rt_run never ran. Its end is still carried out (rt_end_call: ndmonlib's mon_rt_ended, the job
 * slot freed, the ABORT that waits in sx_nd100_rt_wait_aborted woken); without it ABORT waited for
 * ever and the slot kept a job that rt_release frees (BUGS S101, seen on Windows, where the new
 * thread started after the ABORT). The registers are the ones RT was to start it with: it never
 * ran, so nothing changed them. */
static void rt_not_run(void *state, SxProgram *p)
{
    (void)state;
    RtJob *j = p->instance;
    if (j == NULL)
    {
        return;
    }
    memcpy(j->regs, j->img.regs, sizeof j->regs);
    (void)snprintf(j->ended_text, sizeof j->ended_text, "%s ended: aborted", j->prog->name); /* rt_run's text */
    (void)sx_kernel_call(p->kernel, rt_end_call, j, NULL);
}

static void rt_release(SxProgram *p)
{
    RtJob *j = p->instance;
    if (j != NULL)
    {
        SDL_free(j->words);
        SDL_free(j->words2);
        SDL_free(j);
        p->instance = NULL;
    }
}

static const SxSubsystem RT_SUBSYSTEM = {.name = "ND-100 RT",
                                         .engine = "nd100x",
                                         .machine = SX_MACHINE_ND100,
                                         .places = SX_ND100_MACHINES,
                                         .claims = rt_claims,
                                         .bring_up = rt_bring_up,
                                         .take_down = rt_take_down,
                                         .prepare = rt_prepare,
                                         .run = rt_run,
                                         .stop = stop_run,
                                         .not_run = rt_not_run,
                                         .release = rt_release,
                                         .window_memory = NULL};

const SxSubsystem *sx_nd100_rt_subsystem(void)
{
    return &RT_SUBSYSTEM;
}

int sx_nd100_rt_attach(SxSubsystems *ss,
                       void (*out)(void *host, uint16_t terminal_no, const uint8_t *bytes, size_t count))
{
    if (ss == NULL || sx_subsystems_state(ss, &RT_SUBSYSTEM) == NULL)
    {
        return -1;
    }
    if (s_rt.lock == NULL)
    {
        s_rt.lock = SDL_CreateMutex();
        s_rt.ended = SDL_CreateCondition();
        if (s_rt.lock == NULL || s_rt.ended == NULL)
        {
            return -1;
        }
    }
    s_rt.ss = ss;
    s_rt.out = out;
    const MonRtHost host = {.start = rt_start, .abort = rt_abort, .woken = rt_woken, .context = &s_rt};
    mon_rt_set_host(&host);
    return 0;
}
