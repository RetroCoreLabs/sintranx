/*
 * run.h - running a program from the sintranx shell: find its file, give its terminal to
 * ndmonlib, run it on nd100x (:PROG, :BPUN) or nd500x (:DOM), its MON calls on the kernel
 * thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decisions, 2026-12-01 (src/docs/os-design.md): one shell picks the machine by file
 * type; one SINTRAN core, touched only by the kernel thread; a running program reads and
 * writes its terminal through ndmonlib's SINTRAN III terminal driver, not the shell's editor.
 *
 * The emulators' side is their run-one-program libraries (nd100x and nd500x
 * docs/RUN-PROGRAM-LIBRARY.md): nd100_run for the ND-100, nd500_run for the ND-500.
 *
 * Threads: a program runs on the thread of the terminal that started it. Each of its MON
 * calls is queued to the kernel thread and the terminal thread waits for it (kernel.h).
 * nd100x has one CPU per process, so one ND-100 program runs at a time; a second terminal
 * waits until the first program ends. A MON call that waits for a key holds the kernel thread
 * (src/docs/BUGS.md S6), so for now only one program of either kind runs at a time.
 */
#ifndef SX_RUN_H
#define SX_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "kernel.h"
#include "proc.h"

typedef enum
{
    SX_PROG_NONE = 0, /* no such program file */
    SX_PROG_ND100,    /* :PROG or :BPUN (or a file named exactly, not :DOM): nd100x */
    SX_PROG_ND500     /* :DOM: nd500x */
} SxProgKind;

/**
 * @brief Find the program file a typed name means, in one folder.
 *
 * The rule of the nd100x shell's RUN-PROGRAM (nd100x src/frontend/nd100x/nd100x_shell.c,
 * resolve_program_file), with :DOM added: names are compared without regard to case; a file
 * named exactly as typed wins, then NAME.BPUN, then NAME.PROG, then NAME.DOM. A side file
 * (NAME.TYPE.xat, the file rights of ndmonlib) is never a program.
 *
 * @param dir  The folder.
 * @param name The typed name.
 * @param out  Receives the host path of the file.
 * @param size Room in out.
 * @return The kind of program, or SX_PROG_NONE when no file matches or an argument is bad.
 */
SxProgKind sx_program_find(const char *dir, const char *name, char *out, size_t size);

/* Opaque: only run.c sees the fields. */
typedef struct SxRunner SxRunner;
typedef struct SxSession SxSession;

/**
 * @brief Set up the machines programs run on: the ND-100 as `nd100x --shell` has it
 *        (nd100_run_machine_defaults / nd100_run_machine_start).
 * @param k    The kernel thread; the SINTRAN core must be started on it (core.h).
 * @param root The SINTRAN root folder programs are looked for in.
 * @param why  Receives why it failed.
 * @param whyn Room in why.
 * @return The runner, or NULL (why says why).
 */
SxRunner *sx_runner_create(SxKernel *k, const char *root, char *why, size_t whyn);

/**
 * @brief Take the machines down. No program may be running.
 * @param r The runner; NULL does nothing.
 */
void sx_runner_destroy(SxRunner *r);

/**
 * @brief The folder programs are looked for in.
 * @param r The runner.
 * @return The folder; "." when r is NULL.
 */
const char *sx_runner_root(const SxRunner *r);

/**
 * @brief A terminal's SINTRAN session: ndmonlib's MonSession, made on the kernel thread, with
 *        the terminal window as its console.
 * @param r   The runner.
 * @param con The terminal's console; it must outlive the session.
 * @return The session, or NULL.
 */
/**
 * @brief Set the user every new session starts as (the desktop's user). SYSTEM until set.
 * @param r The runner.
 * @param user A user named in the root's USERS.JSON (any case).
 * @param why Gets the reason on failure.
 * @param whyn Size of why.
 * @return 0, or -1 when the user is not in USERS.JSON (the user is then unchanged).
 */
int sx_runner_set_user(SxRunner *r, const char *user, char *why, size_t whyn);

/** @brief The user new sessions start as. */
const char *sx_runner_user(const SxRunner *r);

/**
 * @brief Give the runner the process table: each program it runs then has a record (proc.h)
 *        for the time it runs, ended on every way out of the run. Call before any program runs.
 * @param r The runner; NULL does nothing.
 * @param t The table, which must outlive the runner; NULL (as at first): no records.
 */
void sx_runner_set_procs(SxRunner *r, SxProcTable *t);

SxSession *sx_session_create(SxRunner *r, SxConsole *con);

/**
 * @brief Free a session. No program may be running in it.
 * @param r The runner.
 * @param s The session; NULL does nothing.
 */
void sx_session_destroy(SxRunner *r, SxSession *s);

/**
 * @brief Stop the program running in a session (from another thread, e.g. its window
 *        closing). The run ends at its next instruction slice.
 * @param s The session; NULL does nothing.
 */
void sx_session_abort(SxSession *s);

/**
 * @brief Find the program a line names, as SINTRAN III did at the @ prompt (ndmonlib
 *        mon_command_program: the logged-in user's files, then SYSTEM's; no type: :PROG only;
 *        a type as typed; abbreviations), for this session, on the kernel thread.
 * @param r     The runner.
 * @param s     The session.
 * @param line  The line; its first word is the program name.
 * @param path  Receives the host file to load.
 * @param pathn Size of path.
 * @param args  Receives the rest of the line (a pointer into line).
 * @param why   Receives why, when the result is -1.
 * @param whyn  Size of why.
 * @return 1 found (path, args set); 0 refused, and SINTRAN III's text ("NAME", NO SUCH FILE
 *         NAME or AMBIGUOUS FILE NAME) is already printed; -1 a form not measured, or a bad
 *         argument (why says which).
 */
int sx_session_program(SxRunner *r, SxSession *s, const char *line, char *path, size_t pathn,
                       const char **args, char *why, size_t whyn);

/**
 * @brief Print SINTRAN III's answer to a command name that fits more than one command (CR LF,
 *        AMBIGUOUS COMMAND, CR LF, an empty line; ndmonlib mon_command_prompt_ambiguous).
 * @param r The runner.
 * @param s The session.
 * @return 0; -1 on a bad argument or when the kernel thread did not take the call.
 */
int sx_session_ambiguous(SxRunner *r, SxSession *s);

/**
 * @brief Which CPU runs a program file: .DOM is ND-500, anything else ND-100.
 * @param path The file.
 * @return SX_PROG_ND500 or SX_PROG_ND100; SX_PROG_NONE when path is NULL.
 */
SxProgKind sx_program_kind(const char *path);

/* How the last command line of a session ended (sx_session_result). */
typedef struct
{
    uint64_t lines;   /* command lines finished in the session so far */
    bool ran_program; /* the last line ran a program */
    bool program_ok;  /* ... and it ended by itself */
    char text[1024];  /* ... else why it did not (a stop notice, "aborted") */
} SxLineResult;

/**
 * @brief The shell has finished a command line: publish what it did (a program run by
 *        sx_run_program during the line, or nothing) and count the line.
 * @param s The session; NULL does nothing.
 */
void sx_session_line_done(SxSession *s);

/**
 * @brief Carry out a SINTRAN III command that ndmonlib carries out itself (mon_command.h:
 *        CREATE-FILE, DELETE-FILE, TERMINAL-MODE), for this session, on the kernel thread.
 *        Messages go to the session's window as SINTRAN III printed them.
 * @param r       The runner.
 * @param s       The session.
 * @param command The full command name (as the shell's lookup gave it).
 * @param params  The text after the command name.
 * @param why     Receives why, when the result is not 0.
 * @param whyn    Size of why.
 * @return 0 done; 1 ndmonlib does not carry out this command; 2 SINTRAN III asks for a
 *         parameter: why holds the prompt text exactly as printed ("FILE NAME: "), and the
 *         caller prints it, reads the answer and calls again with the parameters filled in;
 *         -1 a form of it that was not measured (why says which), or a bad argument.
 */
int sx_session_command(SxRunner *r, SxSession *s, const char *command, const char *params,
                       char *why, size_t whyn);

/**
 * @brief Read how the last command line ended; safe from any thread.
 * @param s   The session.
 * @param out Receives the result; zeroed when s is NULL.
 */
void sx_session_result(SxSession *s, SxLineResult *out);

/**
 * @brief Run a program in a session, on the calling thread, until it ends.
 * @param r    The runner.
 * @param s    The session.
 * @param kind What sx_program_find said.
 * @param path The program file.
 * @param args The rest of the command line (MON 12B gives it to the program); may be "".
 * @param msg  Receives what to tell the user when the run did not end normally: the stop
 *             notice of a MON call, a load failure; "" after a normal end.
 * @param msgn Room in msg.
 * @return 0 when the program ended by itself; -1 otherwise (msg says why).
 */
int sx_run_program(SxRunner *r, SxSession *s, SxProgKind kind, const char *path,
                   const char *args, char *msg, size_t msgn);

/**
 * @brief Run fn on the kernel thread with session s served: ndmonlib's logged-in user, open
 *        files and terminal are s's for the length of the call, so every rights check is made
 *        as s's user. For callers outside run.c, such as the native call layer.
 * @param r The runner.
 * @param s The session to serve.
 * @param fn The work; runs on the kernel thread, must not wait for input.
 * @param arg Passed to fn.
 * @param result Gets fn's return value (may be NULL).
 * @return 0 when fn ran, -1 when it did not (bad arguments, kernel stopped).
 */
int sx_session_kernel_call(SxRunner *r, SxSession *s, int (*fn)(void *arg), void *arg,
                           int *result);

#endif
