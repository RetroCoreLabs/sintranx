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
 * Threads: a program runs on a thread of its own (subsys/program.h) while the shell of its
 * terminal waits. Each of its MON calls is queued to the kernel thread and the program's thread
 * waits for it (kernel.h). How many programs of a kind run at a time is its subsystem's count
 * of places (subsys.h); the next one waits until a place is free.
 */
#ifndef SX_RUN_H
#define SX_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "kernel.h"

struct MonCommandStep; /* ndmonlib mon_command_line.h */
#include "proc.h"
#include "subsys.h"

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

struct SxTad;

/** @brief Give the runner its TADADM host (tad/tad.h), set once before any terminal; NULL none. */
void sx_runner_set_tad(SxRunner *r, struct SxTad *tad);

/** @brief The runner's TADADM host; NULL when none or r is NULL. */
struct SxTad *sx_runner_tad(SxRunner *r);

/** @brief The kernel thread the runner was made with; NULL when r is NULL. */
SxKernel *sx_runner_kernel(SxRunner *r);

/**
 * @brief The folder programs are looked for in.
 * @param r The runner.
 * @return The folder; "." when r is NULL.
 */
const char *sx_runner_root(const SxRunner *r);

/**
 * @brief Is the user in the root's USERS.JSON (any case)? Who may log in as it is another check.
 * @param r The runner.
 * @param user The name.
 * @param why Gets the reason when not.
 * @param whyn Size of why.
 * @return 0, or -1.
 */
int sx_runner_check_user(SxRunner *r, const char *user, char *why, size_t whyn);

/**
 * @brief Give the runner the process table: each program it runs has a record (proc.h) from its
 *        start, also while it waits for its machine, until its end. Call before any program
 *        runs; without a table no program is started.
 * @param r The runner; NULL does nothing.
 * @param t The table, which must outlive the runner.
 */
void sx_runner_set_procs(SxRunner *r, SxProcTable *t);

/** @brief The registry of the runner's subsystems (NULL: NULL). */
SxSubsystems *sx_runner_subsystems(SxRunner *r);

/**
 * @brief A terminal's SINTRAN session: ndmonlib's MonSession, made on the kernel thread, with
 *        the terminal window as its console.
 * @param r   The runner.
 * @param con The terminal's console; it must outlive the session.
 * @param user The user it is logged in as, checked by the caller.
 * @param login The log-in session it belongs to (session.h); it takes a place there until
 *              sx_session_destroy. The runner must have its process table (sx_runner_set_procs)
 *              for another than 0.
 * @return The session, or NULL (also when the log-in session is unknown or ending).
 */
SxSession *sx_session_create(SxRunner *r, SxConsole *con, const char *user, uint32_t login);

/**
 * @brief A session of a desktop program that only works with files (the file browser, the editor):
 *        as sx_session_create, but without a terminal's number and not in ndmonlib's session list.
 */
SxSession *sx_session_create_plain(SxRunner *r, SxConsole *con, const char *user, uint32_t login);

/* SINTRAN III's terminal 1, the operator console: the first logical device number of ndmonlib's
 * terminal list (mon_system_set_terminals; the lane-2 pack's list starts with 1). */
#define SX_CONSOLE_TERMINAL 1u

/**
 * @brief Make con terminal 1's console, kept from boot to the end (the app's console window shows
 *        it). From then on a session made by sx_session_create gets the first free terminal of
 *        ndmonlib's list other than terminal 1 (44B on the lane-2 list), terminal 1 is only for
 *        sx_session_create_console, and bytes ndmonlib or an RT program writes on terminal 1
 *        while no session has it go to con (as on lane 2 they come out on the console with
 *        nobody logged in there). Call once, before any session is made.
 * @param r   The runner; NULL does nothing.
 * @param con The console; it must outlive the runner.
 */
void sx_runner_set_console(SxRunner *r, SxConsole *con);

/** @brief The console sx_runner_set_console gave, or NULL. */
SxConsole *sx_runner_console(const SxRunner *r);

/**
 * @brief A session on terminal 1 with the runner's console (sx_runner_set_console), logged in as
 *        user, as sx_session_create otherwise.
 * @return The session, or NULL: no console was set, terminal 1 has a session already, or as
 *         sx_session_create.
 */
/**
 * @brief A runner session over a session the runner did not make: a TAD's (tad/tad.c), so a
 *        program typed inside a CONNECT-TO connection runs in the TAD's own MonSession, with the
 *        link's console (mon->console) and the TAD's terminal number (mon->terminal_no).
 *        sx_session_program and sx_run_program work on it as on a window's session; what the
 *        runner itself prints goes to the link on the kernel thread. sx_session_destroy frees
 *        only the runner's part: the TAD ends its MonSession at its own log-out.
 * @param r     The runner.
 * @param mon   The TAD's session, logged in, with its console set; it must outlive the result.
 * @param login The desktop log-in session the programs belong to; 0: none.
 * @param record Where the TAD keeps the session; set on the kernel thread in the same call that
 *               hooks the console, so the link's end finds one or the other, never half. NULL: none.
 * @return The session; NULL when an argument is missing or memory ran out.
 */
SxSession *sx_session_create_tad(SxRunner *r, struct MonSession *mon, uint32_t login,
                                 SxSession **record);

/**
 * @brief While a program runs on a TAD, the TAD's console is the runner session's own over the
 *        link's console (so the slicer and the P of the program follow it). This puts the link's
 *        console back at once and drops the link from the session: for the connection's end, on
 *        the kernel thread, before ndmonlib closes the link (mon_tad_link_close). Later reads of
 *        the program give no byte and its writes are dropped. sx_session_destroy does the same.
 * @param s A session from sx_session_create_tad; any other or NULL: nothing happens.
 */
void sx_session_tad_release(SxSession *s);

/**
 * @brief Whether a TAD's program session still holds the link's console (sx_session_tad_release
 *        not yet given). For tests.
 * @param s A session from sx_session_create_tad; any other or NULL: false.
 */
bool sx_session_tad_linked(const SxSession *s);

struct MonSlicerNow;
/**
 * @brief What the time slicer is told about a session now (ndmonlib mon_slicer.h): state, on the
 *        CPU, P. On the kernel thread. For tests.
 * @return 0; -1 when an argument is NULL.
 */
int sx_runner_slicer_now(struct MonSession *m, struct MonSlicerNow *out);

SxSession *sx_session_create_console(SxRunner *r, const char *user, uint32_t login);

/**
 * @brief Terminal 1's log-in as SINTRAN III does it (owner decision 2026-12-11; nd-lang
 *        docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md section 3): nothing is
 *        printed and every key is dropped until ESCAPE; ESCAPE gives ndmonlib's log-in header and
 *        "ENTER " (mon_login_begin: CR LF, the date line, the version line, the system name line,
 *        CR LF, "ENTER "); then the name and the password as ndmonlib takes them (mon_login_byte),
 *        checked by sx_password_check, a wrong one answered after mon_login_delay_ms; every 15 s
 *        without a key mon_login_tick, and when it gives up the terminal waits for ESCAPE again.
 *        Any user of the root's USERS.JSON may log in. Waits; not on the kernel thread or the UI's.
 * @param r     The runner, with its console (sx_runner_set_console).
 * @param login The desktop log-in session the SINTRAN session belongs to (session.h).
 * @return The session on terminal 1, logged in as the user typed; NULL when the console was
 *         closed (sx_console_close), r has no console, or terminal 1 has a session already.
 */
SxSession *sx_session_console_login(SxRunner *r, uint32_t login);

/**
 * @brief A terminal window's terminal after LOGOUT, as SINTRAN III leaves it (lane 2: the time
 *        line and --EXIT--, then nothing until ESCAPE): every key is dropped until ESCAPE, then
 *        the same log-in as sx_session_console_login, on the same session and terminal number.
 *        Any user of USERS.JSON may log in. Waits; not on the kernel thread or the UI's.
 * @param r The runner.
 * @param s The window's session, logged out by LOGOUT.
 * @return 0 when a user is logged in on s again; -1 when the console was closed or an argument
 *         is NULL.
 */
int sx_session_terminal_relogin(SxRunner *r, SxSession *s);

/**
 * @brief The session's terminal is at the other end of a network line (net/line.h), not a
 *        window. LOGOUT at @ ends it, programs may not make the window call (MON 175B), and a
 *        program waits in room before each monitor call. Before the first program runs.
 * @param s    The session; NULL does nothing.
 * @param room Returns when the line can take text, or *stop is not 0. On the program's thread.
 * @param ctx  Passed to room; it must outlive the session.
 */
void sx_session_set_line(SxSession *s, void (*room)(void *ctx, const volatile int *stop),
                         void *ctx);

/** @brief Wait, on the shell's thread, until a line can take text; a window always can. */
void sx_session_wait_room(SxSession *s);

/** @brief Was sx_session_set_line called? false when s is NULL. */
bool sx_session_is_line(const SxSession *s);

/**
 * @brief Is terminal_no held by a session whose terminal is a network line (sx_session_set_line)?
 *        false for a terminal window, a terminal no session of this runner holds (a TAD's with no
 *        program running, or none at all), or r NULL. Walks ndmonlib's session list and waits for
 *        nothing, so it may be called on the kernel thread (inside sx_kernel_call).
 * @param r           The runner.
 * @param terminal_no SINTRAN's logical device number of the terminal.
 */
bool sx_runner_terminal_is_line(SxRunner *r, uint16_t terminal_no);

/**
 * @brief Free a session. No program may be running in it.
 * @param r The runner.
 * @param s The session; NULL does nothing.
 */
void sx_session_destroy(SxRunner *r, SxSession *s);

/**
 * @brief Stop the program running in a session (from another thread, e.g. its window
 *        closing): sx_program_stop. The run ends at its next instruction slice.
 * @param s The session; NULL does nothing.
 */
void sx_session_abort(SxSession *s);

/* The session's SINTRAN line editor (ndmonlib MonSession.line_edit), the one MONED uses for a
 * program's device-0 read. The shell's @ prompt uses it only while no program of the session
 * runs; the kernel thread uses it only while one does. NULL for NULL. */
struct MonLineEdit *sx_session_line_edit(SxSession *s);

/* The user the session is logged in as (empty before a log-in); NULL for NULL. Read it on the
 * session's own terminal thread: a log-in (ENTER) on that thread changes it. */
const char *sx_session_user(const SxSession *s);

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
 * @return 1 found (path, args set); 2 the word names a reentrant subsystem (path its name, args
 *         set; start it with sx_run_subsystem); 0 refused, and SINTRAN III's text ("NAME", NO SUCH
 *         FILE NAME, AMBIGUOUS FILE NAME or AMBIGUOUS SUBSYSTEM) is already printed; -1 a form not
 *         measured, or a bad argument (why says which).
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
 * @brief Every program run by this runner writes a monitor-call log (sintranx --mon-log): a
 *        file per run in <root>/MON-LOG, written by ndmonlib's mon_call_log.h (each call, its
 *        inputs and outputs, octal). NULL does nothing.
 */
void sx_runner_set_mon_log(SxRunner *r, bool all);

/** @brief Every program run in this session writes a monitor-call log (MCP mon_log). */
void sx_session_set_mon_log(SxSession *s, bool on);

/** @brief The next program run in this session writes a monitor-call log (MON-LOG <program>). */
void sx_session_mon_log_next(SxSession *s);

/**
 * @brief The last monitor-call log file of the session.
 * @return 0 and the path in out; -1 when the session has written none (out gets "").
 */
int sx_session_mon_log_path(SxSession *s, char *out, size_t n);

/* How the last command line of a session ended (sx_session_result). */
typedef struct
{
    uint64_t lines;   /* command lines finished in the session so far */
    bool ran_program; /* the last line ran a program */
    bool program_ok;  /* ... and it ended by itself */
    bool in_line;     /* the shell has taken a line and not finished it (a program may run) */
    char text[1024];  /* ... else why it did not (a stop notice, "aborted") */
} SxLineResult;

/**
 * @brief The shell has taken a whole command line and starts on it: sx_session_result says
 *        in_line until sx_session_line_done. The MCP tool run waits for that to clear before
 *        it types (BUGS S51).
 * @param s The session; NULL does nothing.
 */
void sx_session_line_taken(SxSession *s);

/**
 * @brief A line typed at the @ prompt was taken: the time slicer's break bit for the terminal's
 *        background program (ndmonlib mon_slicer_line_typed). Not on the kernel thread.
 * @param r The runner; NULL does nothing.
 * @param s The session; NULL does nothing.
 */
void sx_session_line_typed(SxRunner *r, SxSession *s);

struct MonSession;
/**
 * @brief The P register of the session's ND-100 program now, for LIST-RT-PROGRAMS (mon_slicer.h).
 *        From the program's own thread; an atomic store only.
 * @param m The program's ndmonlib session; one not of a terminal does nothing.
 * @param p The P register.
 */
void sx_session_note_p(struct MonSession *m, uint16_t p);

/**
 * @brief The session's ndmonlib record. Read and change it only on the kernel thread.
 * @param s The session, or NULL.
 * @return Its MonSession, or NULL.
 */
struct MonSession *sx_session_mon(SxSession *s);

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
 * @brief Run a program in a session (program.h: on a thread of its own) and wait for its end.
 * @param r    The runner.
 * @param s    The session.
 * @param path The program file.
 * @param args The rest of the command line (MON 12B gives it to the program); may be "".
 * @param msg  Receives what to tell the user when the run did not end normally: the stop
 *             notice of a MON call, a load failure; "" after a normal end.
 * @param msgn Room in msg.
 * @return 0 when the program ended by itself; -2 on a user break (msg holds the text SINTRAN III
 *         prints, ready for the terminal); -1 otherwise (msg says why).
 */
int sx_run_program(SxRunner *r, SxSession *s, const char *path, const char *args, char *msg,
                   size_t msgn);

/**
 * @brief Run the reentrant subsystem the last sx_session_program of this session found (it
 *        returned 2), as sx_run_program runs a file: on the ND-100 subsystem, from the
 *        subsystem's segment (nd100x nd100_run_load_reentrant), P its start, the registers the
 *        program before left. Same answers as sx_run_program; -1 when none was found.
 */
int sx_run_subsystem(SxRunner *r, SxSession *s, const char *args, char *msg, size_t msgn);

/**
 * @brief After a line that gave MON_COMMAND_BINARY (LOAD-BINARY, PLACE-BINARY, GOTO-USER): the words
 *        ndmonlib read were written into the session's ND-100 memory on the kernel thread, in the
 *        same call that carried the line out (nd100.h sx_nd100_session_place).
 * @param why Gets why the words could not be placed; "" when they were, or there were none.
 * @param start Gets whether to start, and at (*address).
 * @return 0; -1 when the last line gave no MON_COMMAND_BINARY or the words were not placed (why).
 */
int sx_session_binary(SxSession *s, bool *start, uint16_t *address, char *why, size_t whyn);

/**
 * @brief Start the session's ND-100 memory at address, as it is (no load): LOAD-BINARY's start and
 *        GOTO-USER. name (the command) names the program's record. Same answers as sx_run_program.
 */
int sx_run_binary(SxRunner *r, SxSession *s, const char *name, uint16_t address, char *msg,
                  size_t msgn);

/**
 * @brief A :BPUN the @ prompt's program look-up found (sx_session_program gave 1 and a .BPUN path):
 *        ndmonlib reads it as LOAD-BINARY does (mon_command_load_binary_path; BUGS S98) and prints
 *        LOAD-BINARY's texts; the words go into the session's ND-100 memory as for LOAD-BINARY.
 * @return 1: read, then sx_session_binary says whether and where to start; 0: refused and printed
 *         (END OF FILE); -1: not done (why).
 */
int sx_session_found_bpun(SxRunner *r, SxSession *s, const char *path, char *why, size_t whyn);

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

/**
 * @brief Set the SINTRAN terminal type of a session's own terminal, where MON 16B
 *        GetTerminalType reads it (ndmonlib mon_set_terminal_type, device 1). The number is
 *        one of the system's VTM list (DDBTABLES-G06:VTM: 6 DEC VT100, 93 Tandberg
 *        TDV 2200/9S ND-NOTIS).
 * @param r    The runner.
 * @param s    The session.
 * @param type The type number.
 * @return 0 when set, -1 when not (bad arguments, kernel stopped).
 */
int sx_session_set_terminal_type(SxRunner *r, SxSession *s, int32_t type);

/**
 * @brief The type word of the session's own terminal (device 1), as SET-TERMINAL-TYPE stored it and
 *        GET-TERMINAL-TYPE reads it (ndmonlib mon_get_terminal_type).
 * @return 0 and *type; -1 with no runner, session or type, or when the kernel thread did not take the
 *         call.
 */
int sx_session_terminal_type(SxRunner *r, SxSession *s, int32_t *type);

/**
 * @brief Whether key is a user break on the session's own terminal (device 1): its escape character
 *        with the escape function on (ndmonlib mon_is_escape_break).
 * @return 1 a break, 0 not; -1 with no runner or session, or when the kernel thread did not take the call.
 */
int sx_session_escape_break(SxRunner *r, SxSession *s, int key);

/**
 * @brief The error device's report for a program that ended with a fault, when the session is on
 *        terminal 1, the console, which is the error device on the lane-2 pack (nd-lang
 *        docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md). Measured for
 *        "ERROR 24 AT <address>; PRIVILEGED INSTRUCTION" only:
 *        "\r\nERROR   * 15B:44B * YYYY-MM-DD HH:MM:SS * BAK01.<address>B\r\n" "          SINTRAN III
 *        Runtime System\r\n" "          Privileged instruction\r\n", SINTRAN III's date. A fault on
 *        another terminal prints nothing anywhere (BUGS S75: terminal 39); the reports of other
 *        faults are not measured and give none (PLAN B9).
 * @param s    The session.
 * @param msg  The fault's text as the run gave it (the ERROR line).
 * @param out  Gets the report.
 * @return 0 and out; -1 when there is no report to print.
 */
int sx_session_error_report(const SxSession *s, const char *msg, char *out, size_t outn);

/**
 * @brief The error device's report ndmonlib left for the program that just ended (65B ErrorMessage: CR LF,
 *        "ERROR   * 15B:35B * <date> * BAKnn.<address>B" and three lines indented 10; ndmonlib BUGS M173,
 *        mon_error_report_take), taken on the kernel thread and cleared there. Printed only by the
 *        console's session, terminal 1, which is the error device; on another terminal it is cleared
 *        and printed nowhere, as for the ERROR 24 report (BUGS S75: terminal 39).
 * @param r    The runner.
 * @param s    The session whose program ended.
 * @param out  Gets the report.
 * @param outn The size of out.
 * @return 0 and out; -1 when there is none for this session to print.
 */
int sx_session_take_mon_report(SxRunner *r, SxSession *s, char *out, size_t outn);

/** The terminal type of a terminal window: 103, "TDV 2200/9S 25 ND-NOTIS" (25 lines) in the
 *  system's VTM list (owner, 2026-12-03). */
#define SX_WINDOW_TERMINAL_TYPE 103

/** The terminal type of a terminal window switched to VT100 (its Terminal menu): 6, "DEC VT100
 *  (80 columns)" in the system's VTM list (DDBTABLES-G06:VTM). */
#define SX_VT100_TERMINAL_TYPE 6

/**
 * @brief Give a terminal window's session the window's terminal type, SX_WINDOW_TERMINAL_TYPE,
 *        where MON 16B reads it.
 * @param r The runner.
 * @param s The window's session.
 * @return 0 when set, -1 when not (bad arguments, kernel stopped).
 */
int sx_session_set_window_type(SxRunner *r, SxSession *s);

/**
 * @brief Write one of sintranx's own texts ("not in sintranx yet", "no such command or program")
 *        where the session's output goes now: inside a MODE job the job's console, which
 *        ndmonlib writes to the job's output file or the terminal (mon_mode.h), as it does with
 *        its own texts. On the kernel thread.
 * @param r    The runner.
 * @param s    The session.
 * @param text The text, ended by 0.
 * @return 1 when written to a job's console; 0 when no job runs (the caller writes the text to
 *         the window); -1 for bad arguments or when the kernel is stopping.
 */
int sx_session_write_text(SxRunner *r, SxSession *s, const char *text);

/**
 * @brief Begin a line typed at the @ prompt through ndmonlib's command list
 *        (mon_command_line.h mon_command_begin), on the kernel thread with s served. A password
 *        check (MON_COMMAND_CHECK) is done there too (mon_command_password_work), so the result
 *        is never CHECK. ndmonlib writes to the session's console.
 * @param r The runner.
 * @param s The session.
 * @param line The line, without its CR.
 * @param step Filled by ndmonlib (prompt, secret, command, why).
 * The host's own list is sintranx's own commands (shell/own_commands.h): MON_COMMAND_HOST with
 * step->own_index for one of them, only when the name fits no SINTRAN III command.
 * @return ndmonlib's result (MON_COMMAND_DONE, _ASK, _NOT_SUPPORTED, _NO_ROW, _NO_SUCH, _EMPTY,
 *         _MODE, _HOST ...); MON_COMMAND_NOT_SUPPORTED with step->why when the call was not made.
 */
int sx_session_line_begin(SxRunner *r, SxSession *s, const char *line,
                          struct MonCommandStep *step);

/**
 * @brief The answer to the question sx_session_line_begin or an earlier answer left open
 *        (mon_command_answer); NULL drops the question (mon_command_cancel) and returns
 *        MON_COMMAND_DONE. As sx_session_line_begin otherwise.
 */
int sx_session_line_answer(SxRunner *r, SxSession *s, const char *answer,
                           struct MonCommandStep *step);

/**
 * @brief The wait of MON_COMMAND_REMOTE (a LIST-FILES or COPY-FILE with a name on another system),
 *        on the calling thread, never on the kernel thread: asks ndmonlib (mon_command_remote_poll)
 *        whether the job has ended, waits for the kernel's news (at most 20 ms) between questions.
 *        The kernel thread runs every other terminal's and program's calls meanwhile.
 * @param gone     NULL, or asked between questions: true gives the job up (the window closed).
 * @return ndmonlib's result (MON_COMMAND_DONE, or MON_COMMAND_NOT_SUPPORTED with step->why), or
 *         SX_REMOTE_GONE when gone said so.
 */
#define SX_REMOTE_GONE (-101) /* no MON_COMMAND_ result has this value (mon_command.h) */
int sx_session_line_remote_wait(SxRunner *r, SxSession *s, struct MonCommandStep *step,
                                bool (*gone)(void *ctx), void *gone_ctx);

/**
 * @brief The end of the wait HOLD asked for (MON_COMMAND_WAIT; mon_command_wait_end), on the
 *        kernel thread: what SINTRAN III prints after the wait goes to the session's console.
 * @param r The runner.
 * @param s The session.
 * @param escaped true when an ESCAPE typed on the terminal ended the wait before its time.
 * @param step The step MON_COMMAND_WAIT came with.
 * @return MON_COMMAND_DONE, or MON_COMMAND_NOT_SUPPORTED with step->why.
 */
int sx_session_line_wait_end(SxRunner *r, SxSession *s, bool escaped, struct MonCommandStep *step);

/**
 * @brief MODE: the innermost job ends (mon_mode.h mon_mode_end), on the kernel thread; the
 *        session's console is the job around it, or its window again.
 * @param r The runner.
 * @param s The session the job runs in.
 */
void sx_session_mode_end(SxRunner *r, SxSession *s);

/**
 * @brief MODE: the next command line of the session's innermost job (mon_mode.h mon_mode_next),
 *        on the kernel thread. The job's console (mon_mode_console) is made the session's
 *        console first, so the line, its questions and a program it starts read the job's file
 *        and write to the job's output. ndmonlib writes the line's echo.
 * @param r The runner.
 * @param s The session the job runs in.
 * @param line Gets the line, without its CR.
 * @param max Size of line.
 * @param why Gets the reason with MON_MODE_STOP.
 * @param why_max Size of why.
 * @return MON_MODE_RUN, MON_MODE_END or MON_MODE_STOP (also when the call was not made).
 */
int sx_session_mode_next(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                         size_t why_max);

/**
 * @brief The next background termination command waiting in the session (ndmonlib mon_mode_termination_next), on the
 *        kernel thread. They wait after a MODE job read its file to the end with termination handling enabled, and
 *        after a user break with user break enabled; the shell carries each out as if typed, without its echo.
 * @param r The runner.
 * @param s The session.
 * @param line Gets the command.
 * @param max Size of line.
 * @param why Gets the reason with -1.
 * @param why_max Size of why.
 * @return 1 and the command in line, 0 when none waits (also when the call was not made), -1 not measured.
 */
int sx_session_termination_next(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                                size_t why_max);

/** @brief Does a MODE job run in the session (mon_mode_running)? false when r or s is NULL. */
bool sx_session_mode_running(SxRunner *r, SxSession *s);

/**
 * @brief A question of a command inside a MODE job (mon_mode_question): ndmonlib writes the
 *        prompt, the job's next line is the answer.
 * @return A malloc'd answer the caller frees; NULL when the file has no whole line left.
 */
char *sx_session_mode_question(SxRunner *r, SxSession *s, const char *prompt);

/**
 * @brief One line typed at the RT LOADER's prompt (ndmonlib mon_rt_loader_line, on the kernel
 *        thread): ndmonlib writes the answer and the next prompt to the session's console.
 * @param r The runner.
 * @param s The session the loader runs in (RT-LOADER gave MON_COMMAND_RT_LOADER).
 * @param line The line, without its CR.
 * @param why Gets the reason when the loader stopped on a form it has not measured.
 * @param why_max Size of why.
 * @return MON_RT_LOADER_MORE, MON_RT_LOADER_EXIT or MON_RT_LOADER_STOP (also when the call was not
 *         made; why says so).
 */
int sx_session_loader_line(SxRunner *r, SxSession *s, const char *line, char *why, size_t why_max);

/** @brief Ends the session's RT LOADER without a text (the window closed, or a form sintranx does
 *         not carry out); nothing when none runs. */
void sx_session_loader_end(SxRunner *r, SxSession *s);

/**
 * @brief MODE: the next line of the session's innermost job for a program that reads its own lines
 *        (the RT LOADER), echoed as it stands with CR LF (mon_mode.h mon_mode_program_line; lane 2
 *        run RTL3). On the kernel thread.
 * @return 1 a line in @p line; 0 the job has no whole line left; -1 not carried out, @p why says why.
 */
int sx_session_mode_program_line(SxRunner *r, SxSession *s, char *line, size_t max, char *why,
                                 size_t why_max);

/**
 * @brief Bytes a program writes to another terminal than its own (ndmonlib mon.h
 *        mon_set_terminal_output, given to ndmonlib when the runner is made). They go to the
 *        window of the session that has terminal_no, as they come; a terminal no window has
 *        drops them. Never waits for the window. On the kernel thread (ndmonlib calls it on the
 *        thread that makes the monitor call, which is the kernel thread in sintranx).
 * @param host The runner (SxRunner *).
 * @param terminal_no SINTRAN's logical device number of the terminal.
 * @param bytes The bytes, without parity bit.
 * @param count How many.
 */
void sx_runner_terminal_output(void *host, uint16_t terminal_no, const uint8_t *bytes,
                               size_t count);

#endif
