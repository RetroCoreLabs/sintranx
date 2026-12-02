/*
 * mon175.c - MON 175B from ND-100 and ND-500 programs (see mon175.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "mon175.h"

#include "mon.h"
#include "mon_calling.h"
#include "mon_wait.h"

#define MON_175B 0175u

static const SxMon175Caller *(*s_find)(const struct MonSession *session);

/* ---- the call ---- */

/* The wait, on the program's thread. The ticket is the mask: sx_win_wait looks at the queue
 * itself, under the service's lock, so an event that came before it is found at once. */
static MonWaitResult wait_event(void *context, uint64_t ticket, int64_t timeout_ms)
{
    const SxMon175Caller *caller = context;
    if (__atomic_load_n(caller->stop, __ATOMIC_ACQUIRE) != 0)
    {
        return MON_WAIT_ABORTED;
    }
    const int st = sx_win_wait(caller->w, caller->owner, (uint32_t)ticket,
                               (timeout_ms < 0) ? -1 : (int32_t)timeout_ms);
    if (__atomic_load_n(caller->stop, __ATOMIC_ACQUIRE) != 0)
    {
        return MON_WAIT_ABORTED;
    }
    return (st == SX_WIN_NO_EVENT) ? MON_WAIT_TIMEOUT : MON_WAIT_WOKEN;
}

/* Run the call; call is what the subsystem's window_memory takes. Returns its status;
 * SX_WIN_MUST_WAIT: the wait is asked for, nothing is answered yet; also when there is no
 * program to answer, which stops it by name. */
static int carry_out(MonContext *ctx, void *call, uint32_t block)
{
    const SxMon175Caller *caller = (s_find != NULL) ? s_find(ctx->session) : NULL;
    if (caller == NULL)
    {
        mon_request_halt(ctx, "175B: this program has no process record for the window call");
        return SX_WIN_MUST_WAIT;
    }
    if (caller->line)
    {
        mon_request_halt(ctx, "175B: this program opens windows; it can only run on the desktop, "
                              "not on a terminal line");
        return SX_WIN_MUST_WAIT;
    }
    const SxWinMemory mem = caller->sub->window_memory(call);
    SxWinWait wait = {0, 0, -1};
    const int st = sx_win_call(caller->w, caller->owner, &mem, block, &wait);
    if (st != SX_WIN_MUST_WAIT)
    {
        return st;
    }
    if (ctx->wait_retry != 0 && ctx->wait_result == MON_WAIT_TIMEOUT)
    {
        return sx_win_end_wait(&mem, block, SX_WIN_NO_EVENT);
    }
    const MonCallWait w = {.wait = wait_event,
                           .context = (void *)(uintptr_t)caller,
                           .ticket = wait.mask,
                           .reason = "window event",
                           .timeout_ms = (ctx->wait_retry != 0) ? ctx->wait_left_ms
                                                                : wait.timeout_ms};
    mon_request_wait(ctx, &w);
    return SX_WIN_MUST_WAIT;
}

static MonResult nd100_entry(MonContext *ctx, MonNd100 *c)
{
    const int st = carry_out(ctx, c, c->a);
    if (st != SX_WIN_MUST_WAIT)
    {
        c->a = (uint16_t)st;
        c->skip = 0; /* one return, the status in A */
    }
    return MON_SUCCESS;
}

static MonResult nd500_entry(MonContext *ctx)
{
    if (ctx->arg_count < 1)
    {
        mon_request_halt(ctx, "175B: no argument (the block's address is argument 1)");
        return MON_SUCCESS;
    }
    const int st = carry_out(ctx, ctx, ctx->arg_addresses[0]);
    if (st != SX_WIN_MUST_WAIT)
    {
        mon_set_success(ctx);
        ctx->set_i1(ctx->cpu, (uint32_t)st); /* W1, as the ND-100's A; K is never set */
    }
    return MON_SUCCESS;
}

int sx_mon175_install(const SxMon175Caller *(*find)(const struct MonSession *session))
{
    s_find = find;
    mon_register(MON_175B, "175B", "US5", "UserDef5", "sintranx window call", nd500_entry,
                 MON_STATUS_VALIDATED, 1);
    return mon_nd100_set_host_call(MON_175B, nd100_entry);
}
