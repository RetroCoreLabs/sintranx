/*
 * snx.h - the .snx subsystem: WebAssembly programs (:SNX) on the libwasmvm engine.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The format and the door are in libwasmvm src/docs/snx-format.md, Part B (owner decisions
 * 2026-12-04): the module imports only snx.mon_call (i32 number, i32 base, i32 block) -> i32,
 * exports "memory" and "_start". `block` is the program address of an ND-500 CALL block (word 0
 * the operand count, then one 32-bit big-endian operand address each, at most 16), all addresses
 * relative to `base`, the byte offset in memory of program address 0. Every call is carried out
 * by ndmonlib's ND-500 path (mon_dispatch) on the kernel thread, the program memory read and
 * written big-endian as an ND-500 program's memory is.
 *
 * The door's answers: 0 done (K clear), > 0 the SINTRAN error code (K set). A call the door
 * cannot do stops the program by name and never returns: unknown call (-1), an address outside
 * memory (-2), a call ndmonlib knows but has not built (-3).
 */
#ifndef SX_SUBSYS_SNX_H
#define SX_SUBSYS_SNX_H

#include "subsys.h"

/* .snx programs that run at the same time; the next one waits. */
#define SX_SNX_PLACES 16

/* The memory limit of a .snx program by default: 64 MiB (snx-format.md B.6). */
#define SX_SNX_MEMORY_DEFAULT (64u * 1024u * 1024u)

/* Operands of one CALL block at most (snx-format.md B.3). */
#define SX_SNX_OPERANDS_MAX 16u

/* Instructions one engine run makes before ESCAPE and the stop flag are looked at. */
#define SX_SNX_SLICE 65536u

/** @brief The subsystem's table. */
const SxSubsystem *sx_snx_subsystem(void);

#endif /* SX_SUBSYS_SNX_H */
