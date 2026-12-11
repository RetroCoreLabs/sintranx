/*
 * kernel.h - the sintranx kernel thread: every MON call from every thread is queued here and
 * run, one at a time and in the order queued, against the one shared SINTRAN core.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner decision, 2026-12-01 (src/docs/os-design.md): MON calls from users' programs, RT
 * programs and the system are queued to ONE kernel thread. The core (ndmonlib's MonSystem and
 * the file system) is only ever touched by that thread, so it needs no locks of its own.
 *
 * A call is a function and a pointer. A CPU's MON handler (nd100x, nd500x) queues a call and
 * waits: sx_kernel_call returns only after the kernel thread has run the function, and gives
 * back its result. The calling CPU does nothing meanwhile, as a real CPU waits in the monitor.
 *
 * Threads: sx_kernel_call from any thread except the kernel thread itself (that would wait
 * for itself forever; it is refused). One mutex inside guards the queue.
 */
#ifndef SX_KERNEL_H
#define SX_KERNEL_H

#include <stdbool.h>
#include <stdint.h>

/** A call run on the kernel thread; its return value is handed back to the caller. */
typedef int (*SxKernelFn)(void *arg);

/* Opaque: only kernel.c sees the fields. */
typedef struct SxKernel SxKernel;

/**
 * @brief Start the kernel thread.
 * @return The kernel, or NULL when memory, a lock or the thread could not be had.
 */
SxKernel *sx_kernel_start(void);

/**
 * @brief Stop the kernel thread and free it. Calls already queued are run first; calls made
 *        after this began are refused. No thread may wait in sx_kernel_call when it returns.
 * @param k The kernel; NULL does nothing.
 */
void sx_kernel_stop(SxKernel *k);

/**
 * @brief Run fn(arg) on the kernel thread and wait for it.
 * @param k      The kernel.
 * @param fn     The call.
 * @param arg    Passed to fn.
 * @param result Receives fn's return value; may be NULL.
 * @return 0 when fn ran; -1 when an argument is bad, the kernel is stopping, or the caller is
 *         the kernel thread itself (fn did not run).
 */
int sx_kernel_call(SxKernel *k, SxKernelFn fn, void *arg, int *result);

/**
 * @brief Whether the calling thread is the kernel thread.
 * @param k The kernel.
 * @return true on the kernel thread; false elsewhere or when k is NULL.
 */
bool sx_kernel_is_current(const SxKernel *k);

/**
 * @brief How many calls the kernel thread has run since it started.
 * @param k The kernel.
 * @return The count; 0 when k is NULL.
 */
unsigned long sx_kernel_calls_run(SxKernel *k);

/** A function the kernel thread runs after every call (sx_kernel_set_after). */
typedef void (*SxKernelAfterFn)(void *ctx);

/**
 * @brief Run fn(ctx) on the kernel thread after every call it runs, before the caller of that
 *        call is woken: the place where work that a call may have started (an XMSG message
 *        queued for a service) is carried on. fn may not call sx_kernel_call.
 * @param k   The kernel; NULL does nothing.
 * @param fn  The function; NULL: none.
 * @param ctx Passed to fn.
 */
void sx_kernel_set_after(SxKernel *k, SxKernelAfterFn fn, void *ctx);

/**
 * @brief Run fn(ctx) on the kernel thread every period_ms, whether calls come or not: the
 *        system's clock (the time slicer's 20 ms basic time unit, ndmonlib mon_slicer_tick).
 *        Ticks a long call held up are made up when it ends. fn may not call sx_kernel_call.
 * @param k         The kernel; NULL does nothing.
 * @param fn        The clock; NULL, or period_ms 0: none.
 * @param ctx       Passed to fn.
 * @param period_ms Milliseconds between ticks.
 */
void sx_kernel_set_clock(SxKernel *k, SxKernelAfterFn fn, void *ctx, unsigned period_ms);

/* More functions run after every call, after the one of sx_kernel_set_after, in the order added:
 * one for each part that serves XMSG letters on the kernel thread besides TADADM (the COSMOS file
 * server, cosmos/fa.h). */
#define SX_KERNEL_AFTER_MORE 4

/**
 * @brief Add a function the kernel thread runs after every call, after the sx_kernel_set_after
 *        one. The same rules: fn may not call sx_kernel_call.
 * @param k   The kernel.
 * @param fn  The function.
 * @param ctx Passed to fn.
 * @return 0, or -1: k or fn NULL, SX_KERNEL_AFTER_MORE already there.
 */
int sx_kernel_add_after(SxKernel *k, SxKernelAfterFn fn, void *ctx);

/**
 * @brief Take a function added by sx_kernel_add_after away again (fn and ctx both equal). Called
 *        on the kernel thread (inside a call), fn is not running then and never runs again; from
 *        another thread it may still be running when this returns.
 * @param k   The kernel; NULL does nothing.
 * @param fn  The function.
 * @param ctx Its ctx.
 */
void sx_kernel_remove_after(SxKernel *k, SxKernelAfterFn fn, void *ctx);

/**
 * @brief Tell every thread waiting in sx_kernel_wait_news that something it may wait for has
 *        happened (a job of the COSMOS file client ended: ndmonlib MonFaClientHost.wake). Any
 *        thread, the kernel thread too (an after function).
 * @param k The kernel; NULL does nothing.
 */
void sx_kernel_news(SxKernel *k);

/**
 * @brief The count of sx_kernel_news so far, to pass to sx_kernel_wait_news.
 * @param k The kernel.
 * @return The count; 0 when k is NULL.
 */
uint64_t sx_kernel_news_count(SxKernel *k);

/**
 * @brief Wait, off the kernel thread, until sx_kernel_news has been called since the count `seen`,
 *        timeout_ms has passed, or the kernel stops. The waiter then asks the kernel (sx_kernel_call)
 *        whether its job is done; a wake for another terminal's job only costs that question.
 * @param k          The kernel.
 * @param seen       sx_kernel_news_count before the wait.
 * @param timeout_ms The longest wait.
 * @return The count now.
 */
uint64_t sx_kernel_wait_news(SxKernel *k, uint64_t seen, uint32_t timeout_ms);

#endif
