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

/* A program asked to close that has not ended, and shows no question box of its own, is named
 * in the system's question after this long (owner, 2026-12-03: about 5 seconds). */
#define SX_LOGOUT_ANSWER_MS 5000u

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

/**
 * @brief When the system's question may come: SX_LOGOUT_ANSWER_MS after the last moment a
 *        program's own question box was open; never while one is.
 * @param due The time found last; at first the moment the programs were asked plus
 *            SX_LOGOUT_ANSWER_MS.
 * @param now SDL_GetTicks.
 * @param box_open Whether one of the session's programs shows a question box now.
 * @return The new time; the question comes when now reaches it and no box is open.
 */
uint64_t sx_logout_due(uint64_t due, uint64_t now, bool box_open);

/* What a log-out or a shutdown that waits does next. A shutdown follows the log-out's rules
 * (owner, 2026-12-03, "Same as log-out"): the programs' own boxes first, the system's question
 * only SX_LOGOUT_ANSWER_MS after the last one. */
typedef enum
{
    SX_ASK_WAIT = 0, /* nothing yet */
    SX_ASK_GO,       /* nothing is left, or the system's question was answered yes */
    SX_ASK_CANCEL,   /* Cancel in the system's question, or in a program's own (REFUSE-CLOSE) */
    SX_ASK_SHOW      /* time to show the system's question */
} SxAskStep;

/* What the desktop sees once a frame. */
typedef struct
{
    uint64_t now;  /* SDL_GetTicks */
    size_t left;   /* programs not ended (sx_logout_left, sx_shutdown_left) */
    int answer;    /* the system question's answer, SX_QUESTION_ (notice.h) */
    bool box_open; /* a program shows a question box of its own (sx_logout_box_open) */
    bool refused;  /* a program said no (sx_logout_refused) */
    bool shown;    /* the system's question is up already */
} SxAskSeen;

/**
 * @brief The next step of a log-out or a shutdown that waits; the one rule for both.
 * @param due When the system's question may come (sx_logout_due); moved on while a program's
 *            box is open. At first the moment the programs were asked plus SX_LOGOUT_ANSWER_MS.
 * @param seen What is seen now.
 * @return The step; SX_ASK_WAIT for a NULL argument.
 */
SxAskStep sx_ask_step(uint64_t *due, const SxAskSeen *seen);

/** @brief Whether a program of the session shows a question box of its own (sx_wm_set_box). */
bool sx_logout_box_open(const SxWm *wm, uint32_t session);

/**
 * @brief Whether a program asked to close said no (REFUSE-CLOSE: Cancel in its own question).
 *        Each answer is taken once.
 */
bool sx_logout_refused(SxWinService *w, const SxLogoutAsked *asked);

/**
 * @brief While a log-out waits the desktop is locked; these windows react: the question boxes
 *        of the session's programs and those programs' other windows, and the windows of the
 *        system's question.
 * @param system The system question's program; 0 none.
 */
void sx_logout_unlock(SxWm *wm, SxWinService *w, uint32_t session, uint32_t system);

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
