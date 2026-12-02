/*
 * mon175.c - MON 175B from ND-100 and ND-500 programs (see mon175.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * A page fault must not happen here: the CPU's fault leaves with longjmp to the thread that
 * runs the program, and this is the kernel thread. So every address is looked up without a
 * trap first (nd100x Dbg_ReadVirtualMemory*Space, nd500x nd500_mmu_peek_access), and one that
 * is not there gives BAD-ADDRESS.
 */
#include "mon175.h"

#include <string.h>

#include "mon.h"
#include "mon_calling.h"
#include "mon_wait.h"
#include "nd100_run.h"
#include "nd500_mmu.h"
#include "nd500_run.h"

#define MON_175B     0175u
#define ND100_WORDS  0x10000u
#define ND100_PAGE   1024u
#define ND500_PAGE   ((uint32_t)NBPG)
#define ND500_NO_MAP 0xFFFFFFFFu

static const SxMon175Caller *(*s_find)(const struct MonSession *session);

/* ---- ND-100 memory: word addresses, the first byte is the high half ---- */

/* Are all words there? The space the data instructions use: the alternate page table when PTM
 * is on (nd100x mms_map_virtual_to_physical). Every page a program gets is open for writing
 * (nd100x machine_prog_map_two_bank), so what can be read can be written. */
static bool nd100_there(uint32_t address, size_t words)
{
    if (address >= ND100_WORDS || words > ND100_WORDS - address)
    {
        return false;
    }
    const uint32_t end = address + (uint32_t)words;
    for (uint32_t a = address; a < end; a = (a / ND100_PAGE + 1u) * ND100_PAGE)
    {
        const int v = STS_PAGE_TABLE_MODE_IS_SET ? Dbg_ReadVirtualMemoryDSpace(a)
                                                 : Dbg_ReadVirtualMemoryISpace(a);
        if (v < 0)
        {
            return false;
        }
    }
    return true;
}

static bool nd100_read(void *context, uint32_t address, size_t length, uint8_t *to)
{
    const MonNd100 *c = context;
    if (!nd100_there(address, (length + 1) / 2))
    {
        return false;
    }
    for (size_t i = 0; i < length; i++)
    {
        const uint16_t word = c->read_word(c->cpu, (uint16_t)(address + i / 2));
        to[i] = (uint8_t)(((i % 2) == 0) ? (word >> 8u) : word);
    }
    return true;
}

static bool nd100_write(void *context, uint32_t address, size_t length, const uint8_t *from)
{
    const MonNd100 *c = context;
    if (!nd100_there(address, (length + 1) / 2))
    {
        return false;
    }
    for (size_t i = 0; i < length; i += 2)
    {
        const uint16_t at = (uint16_t)(address + i / 2);
        const uint16_t low = (i + 1 < length) ? from[i + 1]
                                              : (uint16_t)(c->read_word(c->cpu, at) & 0xFFu);
        c->write_word(c->cpu, at, (uint16_t)(((uint32_t)from[i] << 8u) | low));
    }
    return true;
}

/* ---- ND-500 memory: byte addresses in the domain that makes the call ---- */

/* Are all bytes there? A page of a segment that grows on demand is made here, as the CPU's own
 * access would (nd500x nd500_segment_grow_on_fault). */
static bool nd500_there(Nd500Cpu *cpu, uint32_t address, size_t length, bool write)
{
    if (length > 0 && address > UINT32_MAX - (uint32_t)(length - 1))
    {
        return false;
    }
    const uint8_t domain = (uint8_t)cpu->CED;
    for (size_t done = 0; done < length;)
    {
        const uint32_t a = address + (uint32_t)done;
        int writable = 0;
        uint32_t p = nd500_mmu_peek_access(cpu, a, domain, 0, &writable);
        if (p == ND500_NO_MAP && nd500_segment_grow_on_fault(cpu, a, domain) != 0)
        {
            p = nd500_mmu_peek_access(cpu, a, domain, 0, &writable);
        }
        if (p == ND500_NO_MAP || (write && writable == 0))
        {
            return false;
        }
        done += ND500_PAGE - (a % ND500_PAGE);
    }
    return true;
}

static bool nd500_read(void *context, uint32_t address, size_t length, uint8_t *to)
{
    const MonContext *ctx = context;
    if (!nd500_there(ctx->cpu, address, length, false))
    {
        return false;
    }
    for (size_t i = 0; i < length; i++)
    {
        to[i] = ctx->read_byte(ctx->cpu, address + (uint32_t)i);
    }
    return true;
}

static bool nd500_write(void *context, uint32_t address, size_t length, const uint8_t *from)
{
    const MonContext *ctx = context;
    if (!nd500_there(ctx->cpu, address, length, true))
    {
        return false;
    }
    for (size_t i = 0; i < length; i++)
    {
        ctx->write_byte(ctx->cpu, address + (uint32_t)i, from[i]);
    }
    return true;
}

/* ---- the call ---- */

/* The wait, on the program's thread. The ticket is the mask: sx_win_wait looks at the queue
 * itself, under the service's lock, so an event that came before it is found at once. */
static MonWaitResult wait_event(void *context, uint64_t ticket, int64_t timeout_ms)
{
    const SxMon175Caller *caller = context;
    if (*caller->stop != 0)
    {
        return MON_WAIT_ABORTED;
    }
    const int st = sx_win_wait(caller->w, caller->owner, (uint32_t)ticket,
                               (timeout_ms < 0) ? -1 : (int32_t)timeout_ms);
    if (*caller->stop != 0)
    {
        return MON_WAIT_ABORTED;
    }
    return (st == SX_WIN_NO_EVENT) ? MON_WAIT_TIMEOUT : MON_WAIT_WOKEN;
}

/* Run the call. Returns its status; SX_WIN_MUST_WAIT: the wait is asked for, nothing is
 * answered yet; also when there is no program to answer, which stops it by name. */
static int carry_out(MonContext *ctx, const SxWinMemory *mem, uint32_t block)
{
    const SxMon175Caller *caller = (s_find != NULL) ? s_find(ctx->session) : NULL;
    if (caller == NULL)
    {
        mon_request_halt(ctx, "175B: this program has no process record for the window call");
        return SX_WIN_MUST_WAIT;
    }
    SxWinWait wait = {0, 0, -1};
    const int st = sx_win_call(caller->w, caller->owner, mem, block, &wait);
    if (st != SX_WIN_MUST_WAIT)
    {
        return st;
    }
    if (ctx->wait_retry != 0 && ctx->wait_result == MON_WAIT_TIMEOUT)
    {
        return sx_win_end_wait(mem, block, SX_WIN_NO_EVENT);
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
    const SxWinMemory mem = {c, nd100_read, nd100_write};
    const int st = carry_out(ctx, &mem, c->a);
    if (st != SX_WIN_MUST_WAIT)
    {
        c->a = (uint16_t)st;
        c->skip = 0; /* one return, the status in A */
    }
    return MON_SUCCESS;
}

static MonResult nd500_entry(MonContext *ctx)
{
    const SxWinMemory mem = {ctx, nd500_read, nd500_write};
    if (ctx->arg_count < 1)
    {
        mon_request_halt(ctx, "175B: no argument (the block's address is argument 1)");
        return MON_SUCCESS;
    }
    const int st = carry_out(ctx, &mem, ctx->arg_addresses[0]);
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
