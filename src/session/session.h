/*
 * session.h - the log-in sessions: who is logged in, and what is in each session.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md. A log-in session is one log-in of a user: the desktop's, or one over
 * telnet or ssh. It is not a terminal session (SxSession, run/run.h), which is one terminal's
 * SINTRAN side and belongs to a log-in session. Number 0 is sintranx itself and is always open.
 *
 * Terminals and programs take a place in their session and give it back when they have ended, so
 * a session is never removed under a thing that runs in it. A session that is ending gives no
 * places.
 *
 * Threads: any. One lock inside, held for no call out of this file.
 */
#ifndef SX_SESSION_H
#define SX_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SX_LOGIN_USER_MAX 32
#define SX_LOGINS_MAX     64

typedef enum
{
    SX_LOGIN_DESKTOP = 0,
    SX_LOGIN_TELNET,
    SX_LOGIN_SSH
} SxLoginKind;

typedef enum
{
    SX_LOGIN_ACTIVE = 0,
    SX_LOGIN_LOCKED, /* a desktop's: it runs on, the log-in page is shown */
    SX_LOGIN_ENDING  /* logged out: nothing starts in it any more */
} SxLoginState;

/* A session, as a copy. */
typedef struct
{
    uint32_t number;
    char user[SX_LOGIN_USER_MAX];
    SxLoginKind kind;
    SxLoginState state;
    int64_t started; /* SDL_GetCurrentTime: nanoseconds since 1970; 0 when not known */
    unsigned held;   /* places taken in it */
} SxLoginInfo;

/* Opaque: only session.c sees the fields. */
typedef struct SxLogins SxLogins;

/** @brief An empty table, or NULL (out of memory, no lock). */
SxLogins *sx_logins_create(void);

/** @brief Free the table. No other thread may use it. NULL does nothing. */
void sx_logins_destroy(SxLogins *t);

/**
 * @brief A user logs in: a session in state active. The user is checked by the caller.
 * @param t The table.
 * @param user The user.
 * @param kind How. At most one desktop session is active.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return The session's number, never given twice; 0 when refused.
 */
uint32_t sx_login_start(SxLogins *t, const char *user, SxLoginKind kind, char *why, size_t whyn);

/**
 * @brief Lock the active desktop session.
 * @return 0; -1 when the session is not one that is active on the desktop.
 */
int sx_login_lock(SxLogins *t, uint32_t number);

/**
 * @brief Make a locked desktop session the active one.
 * @return 0; -1 when it is not locked or another desktop session is active.
 */
int sx_login_unlock(SxLogins *t, uint32_t number);

/**
 * @brief The session is logged out: it gives no more places. Twice is harmless.
 * @return 0; -1 when there is no such session.
 */
int sx_login_set_ending(SxLogins *t, uint32_t number);

/**
 * @brief Remove a session that is ending and has nothing in it.
 * @return 0; -1 when there is no such session, it is not ending or places are taken in it.
 */
int sx_login_end(SxLogins *t, uint32_t number);

/**
 * @brief Is the session there and not ending? 0 always is; with a NULL table only 0 is.
 */
bool sx_login_open(SxLogins *t, uint32_t number);

/**
 * @brief Take a place in a session, for a terminal or program.
 * @return 0; -1 when the session is not open (sx_login_open).
 */
int sx_login_take(SxLogins *t, uint32_t number);

/** @brief Give a place back. */
void sx_login_give(SxLogins *t, uint32_t number);

/**
 * @brief Copy a session.
 * @return 0; -1 when there is no such session or out is NULL.
 */
int sx_login_info(SxLogins *t, uint32_t number, SxLoginInfo *out);

/**
 * @brief Copy every session, in the order they were started.
 * @param t The table.
 * @param out Gets at most max of them.
 * @param max Room in out.
 * @return How many were written.
 */
size_t sx_logins_list(SxLogins *t, SxLoginInfo *out, size_t max);

/**
 * @brief The locked desktop session of a user (any case); a user has at most one.
 * @return Its number; 0 none.
 */
uint32_t sx_login_locked_of(SxLogins *t, const char *user);

/** @brief The active desktop session; 0 none. */
uint32_t sx_login_desktop(SxLogins *t);

#endif /* SX_SESSION_H */
