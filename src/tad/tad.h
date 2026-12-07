/*
 * tad.h - TADADM in sintranx: another machine (or this one) connects to a TAD with CONNECT-TO,
 * logs in and gives commands. ndmonlib does the SINTRAN side (src/tadadm/mon_tadadm_service.h,
 * mon_tad_driver.h, its BUGS.md M80); this file wires it to the kernel thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Threads: ndmonlib's service runs on the kernel thread, after every kernel call whose work moved
 * the XMSG event counter (sx_kernel_set_after). What the service asks of the host (a session at
 * ENTER, the password check, a command line, ESCAPE in a program, the end) is queued and done on
 * a thread of this file's own, each step as a kernel call, because the password check itself makes
 * kernel calls (session/password.h). Every case ndmonlib stops is kept by name (sx_tad_stop_text)
 * and the service is then stopped; nothing is worked around here.
 */
#ifndef SX_TAD_H
#define SX_TAD_H

#include <stdbool.h>
#include <stddef.h>

#include "run.h"
#include "tasks.h"

/* The prompt lane 2 sent on a TAD after 7SYCN 000Ah (nd-lang
 * docs/measurements/tad-login-lane2-2026-12-07.md section 2). Where its R comes from is NOT KNOWN;
 * it is sent as measured (ndmonlib BUGS.md M80). */
#define SX_TAD_PROMPT "R@"

/* Opaque: only tad.c sees the fields. */
typedef struct SxTad SxTad;

/**
 * @brief Make the TADADM host of a runner and hang it on the kernel thread. TADADM itself is not
 *        started: START-TADADM does that.
 * @param r The runner; must outlive the TADADM host.
 * @return The host, or NULL when memory or its thread could not be had.
 */
SxTad *sx_tad_create(SxRunner *r);

/**
 * @brief Take the host off the kernel thread, end every TAD session and free it.
 * @param t The host; NULL does nothing.
 */
void sx_tad_destroy(SxTad *t);

/**
 * @brief The task list a TAD session's row goes in (Terminal 768 and up).
 * @param t The host. @param tasks The list; NULL: no rows.
 */
void sx_tad_set_tasks(SxTad *t, SxTasks *tasks);

/**
 * @brief Carry out START-TADADM, STOP-TADADM or TADADM (the @TADADM listing) for a terminal.
 * @param t       The host; NULL: every one of the three is refused (not done, why says so).
 * @param command The full command name as ndmonlib found it (MON_COMMAND_NO_ROW).
 * @param params  The text after the name.
 * @param out     Gets the text to print, with its line ends, when done; the reason when not.
 * @param outn    Room in out.
 * @return 0 done; 1 not one of the three (out untouched); -1 not done.
 */
int sx_tad_command(SxTad *t, const char *command, const char *params, char *out, size_t outn);

/**
 * @brief Is the service running (START-TADADM went through, nothing stopped it)?
 * @param t The host. @return true when running.
 */
bool sx_tad_running(SxTad *t);

/**
 * @brief The last case that stopped the service, by name; "" when none.
 * @param t The host. @param out Gets the text. @param n Room in out.
 */
void sx_tad_stop_text(SxTad *t, char *out, size_t n);

/**
 * @brief Wait until the host's own thread has done everything queued so far (for the tests).
 * @param t The host.
 */
void sx_tad_settle(SxTad *t);

#endif /* SX_TAD_H */
