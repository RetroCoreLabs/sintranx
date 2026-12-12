/*
 * time_tool.h - "Time & date", the Control Panel's window on SINTRAN's clock (PLAN J5): a native
 * program whose window is made through MON 175B (window-call-design.md), as the Terminals tool's
 * is (terminals_tool.h). Read only: it shows, it changes nothing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The lines, each from ndmonlib's clock (mon_clock.h), read on the kernel thread:
 *  - SINTRAN date and time: mon_date_host_to_sintran of mon_clock_now, the date every clock call
 *    and file date of this SINTRAN uses;
 *  - host date and time, with the host's time zone (the clock is the host's local time);
 *  - the date rule: SINTRAN's date is the host's MON_DATE_YEARS_BACK years back, fixed (owner's
 *    decision 2026-12-02);
 *  - the clock: the host's, or pinned to a fixed instant (mon_clock_is_deterministic);
 *  - the time since the system start (mon_clock_system_basic_units, basic time units of 1/50 s).
 *
 * Threads: the program's own thread for the window; the clock is read on the kernel thread.
 */
#ifndef TIME_TOOL_H
#define TIME_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"

#define SX_TIME_ROW_MAX 80 /* one line */

/**
 * @brief The window's lines.
 * @param r The runner (its kernel thread reads the clock).
 * @param rows Gets the lines.
 * @param max Room in rows.
 * @return How many lines; 0 when r is NULL or the kernel did not run the read.
 */
size_t sx_time_rows(SxRunner *r, char rows[][SX_TIME_ROW_MAX], size_t max);

/**
 * @brief Set SINTRAN's clock from the text "YYYY-MM-DD HH.MM" (SINTRAN's own date, seconds 0),
 *        through ndmonlib's mon_clock_set on the kernel thread; the clock runs on from there.
 *
 * The answers, in why:
 *  - set: "The clock is set to ... It runs on from there.";
 *  - not the form: how to type it;
 *  - MON_CLOCK_SET_OUT_OF_RANGE: the limits (year 1982-2000, month 1-12, day 1-31, hour 0-24,
 *    minute 0-59, hour 24 only with minute 00);
 *  - MON_CLOCK_SET_NOT_CARVED: "This date can't be set yet: days after 28 are not supported." or
 *    "This time can't be set yet: hour 24 is not supported." (ndmonlib BUGS M126).
 *
 * @param r    The runner.
 * @param text The date and time typed.
 * @param why  Gets the answer.
 * @param whyn Room in why.
 * @return MON_CLOCK_SET_DONE, MON_CLOCK_SET_OUT_OF_RANGE, MON_CLOCK_SET_NOT_CARVED, or -3 when the
 *         text is not the form or the kernel did not run the call (nothing changed).
 */
int sx_time_set(SxRunner *r, const char *text, char *why, size_t whyn);

/**
 * @brief Back to the host's clock: takes away what sx_time_set added (mon_clock_set_offset_zero),
 *        on the kernel thread.
 * @return 0 done; -1 the kernel did not run the call.
 */
int sx_time_use_host(SxRunner *r, char *why, size_t whyn);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Time & date"; the host
 *        given to sx_native_add is the runner (SxRunner *).
 */
const SxNativeProgram *sx_time_tool_program(void);

#endif /* TIME_TOOL_H */
