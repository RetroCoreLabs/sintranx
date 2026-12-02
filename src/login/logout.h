/*
 * logout.h - what a log-out does to the programs of a log-in session, and a shutdown to those of
 * every session: asks them to close, names the ones that are left, ends them.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md sections 3 and 4. The desktop decides when; nothing here waits. UI
 * thread only, as the window manager is.
 */
#ifndef SX_LOGOUT_H
#define SX_LOGOUT_H

#include <stddef.h>
#include <stdint.h>

#include "program.h"
#include "wincall.h"
#include "wm.h"

#define SX_LOGOUT_ASKED_MAX 64

/* The programs that have been asked. */
typedef struct
{
    uint32_t numbers[SX_LOGOUT_ASKED_MAX];
    size_t count;
} SxLogoutAsked;

/**
 * @brief Send CLOSE to the windows with a close box of the session's programs that have not been
 *        asked. Called again for programs whose first window comes later; a program's own
 *        question, which opens after it was asked, gets no CLOSE.
 * @param asked The programs asked so far; zeroed at first.
 */
void sx_logout_ask(const SxWm *wm, SxWinService *w, uint32_t session, SxLogoutAsked *asked);

/**
 * @brief The session's programs a log-out would stop. Programs drawn by the desktop (the file
 *        browser) have nothing to lose and are not among them.
 * @param ss The registry.
 * @param t The process table.
 * @param session The session.
 * @param except A program not counted (the question itself); 0: none.
 * @param names Gets their names with ", " between; "..." when there is no room for all.
 * @param size Room in names.
 * @return How many.
 */
size_t sx_logout_left(SxSubsystems *ss, SxProcTable *t, uint32_t session, uint32_t except,
                      char *names, size_t size);

/** @brief Ask every program of the session to end (sx_program_stop). Twice is harmless. */
void sx_logout_stop(SxSubsystems *ss, SxProcTable *t, uint32_t session);

/**
 * @brief sx_logout_ask for every desktop session, the locked ones too.
 * @param asked The programs asked so far; zeroed at first.
 */
void sx_shutdown_ask(const SxWm *wm, SxWinService *w, SxLogins *logins, SxLogoutAsked *asked);

/**
 * @brief What a shutdown would stop and has to ask about: the shown session's programs by name,
 *        "locked session of USER" for each with programs, "USER over ssh" for each remote user.
 * @param ss The registry.
 * @param t The process table.
 * @param logins The log-in sessions; those that are ending are passed over.
 * @param shown The session the desktop shows; 0: none.
 * @param except A program not counted (the question itself); 0: none.
 * @param names As sx_logout_left's.
 * @param size Room in names.
 * @return How many.
 */
size_t sx_shutdown_left(SxSubsystems *ss, SxProcTable *t, SxLogins *logins, uint32_t shown,
                        uint32_t except, char *names, size_t size);

/* A program that has not ended by then holds up the next no more. */
#define SX_SHUTDOWN_NEXT_MS 2000

/**
 * @brief Stop the programs of session 0 one after the other, the newest first: called until it
 *        answers 0. Does not wait.
 * @param now SDL_GetTicks.
 * @param asked_at When the last one was asked; 0 at first.
 * @return How many are left.
 */
size_t sx_shutdown_stop_system(SxSubsystems *ss, SxProcTable *t, uint64_t now, uint64_t *asked_at);

#endif /* SX_LOGOUT_H */
