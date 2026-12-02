/*
 * nd500_window.c - the memory of an ND-500 program: byte addresses in the domain that makes the call, for the window call (MON 175B).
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
 * trap first (nd500x nd500_mmu_peek_access), and one that is not there gives
 * BAD-ADDRESS.
 */
#include "nd500_window.h"

#include "mon.h"
#include "nd500_mmu.h"
#include "nd500_run.h"

#define ND500_PAGE   ((uint32_t)NBPG)
#define ND500_NO_MAP 0xFFFFFFFFu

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

SxWinMemory sx_nd500_window_memory(void *call)
{
    const SxWinMemory mem = {call, nd500_read, nd500_write};
    return mem;
}
