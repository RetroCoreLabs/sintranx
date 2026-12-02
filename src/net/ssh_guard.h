/*
 * ssh_guard.h - what keeps strangers from wearing the ssh server down: how many connections may
 * wait to log in, and how long each try of a password waits.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Threads: any. The time is given by the caller, so the tests need not wait.
 */
#ifndef SX_SSH_GUARD_H
#define SX_SSH_GUARD_H

#include <stdint.h>

#define SX_SSH_MAX_CONNECTIONS 32 /* logged in or not */
#define SX_SSH_MAX_WAITING     8  /* not logged in yet, all addresses together */
#define SX_SSH_MAX_WAITING_ONE 4  /* not logged in yet, from one address */
#define SX_SSH_DELAY_MAX_MS    10000u
#define SX_SSH_FORGET_MS       (15u * 60u * 1000u) /* tries are forgotten after this */

/* Opaque: only ssh_guard.c sees the fields. */
typedef struct SxSshGuard SxSshGuard;

/** @brief A guard with nothing counted; NULL: out of memory. */
SxSshGuard *sx_ssh_guard_create(void);

/** @brief Free it. NULL does nothing. */
void sx_ssh_guard_destroy(SxSshGuard *g);

/**
 * @brief A connection comes in.
 * @param g The guard.
 * @param addr Its address, without the port.
 * @return 0 taken: it counts as waiting to log in until sx_ssh_guard_logged_in or _leave; -1 a
 *         limit is reached, nothing is counted.
 */
int sx_ssh_guard_connect(SxSshGuard *g, const char *addr);

/**
 * @brief A connection logged in: it is no longer one that waits.
 * @param g The guard.
 * @param addr Its address.
 * @param user Its user; the tries counted for both are forgotten.
 */
void sx_ssh_guard_logged_in(SxSshGuard *g, const char *addr, const char *user);

/**
 * @brief A connection ended.
 * @param g The guard.
 * @param addr Its address.
 * @param waiting It had not logged in.
 */
void sx_ssh_guard_leave(SxSshGuard *g, const char *addr, int waiting);

/**
 * @brief A password is about to be tried. The try is counted at once, so that tries made at the
 *        same time over several connections wait for each other's count.
 * @param g The guard.
 * @param addr The address it comes from.
 * @param user The user named, existing or not (any case).
 * @param now_ms The time, milliseconds from any start.
 * @return How long the answer must wait: one second for each earlier try in a row from the
 *         address or for the user, the larger count, at most SX_SSH_DELAY_MAX_MS.
 */
uint32_t sx_ssh_guard_try(SxSshGuard *g, const char *addr, const char *user, uint64_t now_ms);

#endif /* SX_SSH_GUARD_H */
