/*
 * nd100_window.c - the memory of an ND-100 program: word addresses, the first byte is the high half, for the window call (MON 175B).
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
 * trap first (nd100x Dbg_ReadVirtualMemory*Space), and one that is not there gives
 * BAD-ADDRESS.
 */
#include "nd100_window.h"

#include "mon_calling.h"
#include "nd100_run.h"

#define ND100_WORDS  0x10000u
#define ND100_PAGE   1024u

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

SxWinMemory sx_nd100_window_memory(void *call)
{
    const SxWinMemory mem = {call, nd100_read, nd100_write};
    return mem;
}
