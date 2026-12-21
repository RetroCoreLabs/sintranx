/*
 * nd100.h - the ND-100 subsystem: :PROG and :BPUN on nd100x.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#ifndef SX_SUBSYS_ND100_H
#define SX_SUBSYS_ND100_H

#include "subsys.h"

/* ND-100 programs that run at the same time, each on a CPU of its own; the next one waits. A CPU
 * has 4 MB of memory, of which the pages a program uses are taken. */
#define SX_ND100_MACHINES 16

/** @brief The subsystem's table. */
const SxSubsystem *sx_nd100_subsystem(void);

struct MonSession;
/**
 * @brief Who is told a running ND-100 program's P register: called on the program's own thread
 *        at each MON call and between slices (the runner keeps it for LIST-RT-PROGRAMS, ndmonlib
 *        mon_slicer.h). Set once before any program runs; NULL: nobody.
 */
void sx_nd100_set_note_p(void (*fn)(struct MonSession *m, uint16_t p));

/* ---- A terminal's ND-100 memory (LOAD-BINARY, PLACE-BINARY, GOTO-USER) ----
 * Every ND-100 program of a session runs on that session's one CPU, whose memory is kept between
 * commands and programs until the session ends, as lane 2 measured (nd-lang
 * docs/measurements/load-place-goto-2026-12-10.md section 4). A :PROG or :BPUN file still resets it
 * when it loads (nd100_run_load); LOAD-BINARY and GOTO-USER start in it as it is
 * (SxProgramWhere.binary). */

/**
 * @brief Write words into the session's ND-100 memory, from address on, through page table 1.
 *        Any thread, while no program of the session runs.
 * @return 0; -1 with why set (a block past 177777B, the memory in use, no memory).
 */
int sx_nd100_session_place(struct MonSession *mon, uint16_t address, const uint16_t *words,
                           uint32_t count, char *why, size_t whyn);

/** @brief Free the session's ND-100 memory (LOGOUT, the window closed). No program of it runs. */
void sx_nd100_session_forget(struct MonSession *mon);

/* ---- RT programs (ndmonlib mon_rt.h MonRtHost; plan-xmsg 5b step 5) ----
 * RT <program> hands a program the RT LOADER built to this host. It runs on an ND-100 CPU of its
 * own, on a thread of its own, through sx_program_start like every program (a record in the task
 * list), with a session that has no terminal (MonSession.rt_program). Its device-1 output goes to
 * the console, terminal 1, as lane 2 measured (ndmonlib BUGS M75 has the cases not measured), and
 * each line of it is also copied to the program's log (SYSTEM)NAME:SLOG (plan-rt-services.md
 * section 2), marked there as a sintranx addition (owner, 2026-12-05). At its end the host calls
 * mon_rt_ended with its registers; ABORT sets its stop flag. */

/* Prefix of the path an RT program is started with (sx_program_start): "RT:" and its name. No host
 * file path starts with it. */
#define SX_ND100_RT_PATH "RT:"

/** @brief The RT subsystem's table: add it to the registry beside sx_nd100_subsystem. */
const SxSubsystem *sx_nd100_rt_subsystem(void);

/**
 * @brief Make the RT subsystem ndmonlib's RT host. On the kernel thread, after it was added.
 * @param ss The registry it is in.
 * @param out Writes bytes on a terminal's window (run.c sx_runner_terminal_output); on the kernel
 *        thread, must not wait.
 * @return 0; -1 when the subsystem is not in ss.
 */
int sx_nd100_rt_attach(SxSubsystems *ss,
                       void (*out)(void *host, uint16_t terminal_no, const uint8_t *bytes, size_t count));

/**
 * @brief Wait until every RT program ABORT asked to end has ended (its thread has called
 *        mon_rt_ended, so it is PASSIVE). Lane 2 showed an aborted program PASSIVE straight after
 *        ABORT (nd-lang docs/measurements/rt-commands-lane2-2026-12-06.md, run RTL4). Not on the
 *        kernel thread: a program's end runs there.
 */
void sx_nd100_rt_wait_aborted(void);

/**
 * @brief Every RT program started from now on writes a monitor-call log (sintranx --mon-log,
 *        run.h sx_runner_set_mon_log): ndmonlib mon_call_log.h on the program's own session, one
 *        file per run, <root>/MON-LOG/<NAME>-<date>-<time>-RT-<n>.LOG, closed at its end.
 * @param on true: log; false: runs started after this are not logged.
 */
void sx_nd100_rt_set_mon_log(bool on);

/**
 * @brief The machine nd100x was last set up as (by nd100_bring_up from the ND-1xx machine setting,
 *        SINTRANX/settings/ND100.json): the CX model and the floating point width it runs programs on.
 * @param cpu 100, 110 or 120 (ND-100/CX, ND-110/CX, ND-120/CX); 0 for any other model.
 * @param fpu 32 or 48.
 * @param mmu 1 or 2: the paging system (nd100x g_mms_type, MMS1 or MMS2).
 */
void sx_nd100_machine(int *cpu, int *fpu, int *mmu);

#endif /* SX_SUBSYS_ND100_H */
