/*
 * password.h - the check and the change of a user's password.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-sessions.md section 8. The kernel thread only reads and writes the values
 * (ndmonlib mon_password.h); the slow hash is worked out on the calling thread. So these may be
 * called on any thread but the kernel's, and not on one that must not wait (the desktop's).
 * Nothing here waits longer after a wrong text: the caller does. No text is kept or logged.
 */
#ifndef SX_PASSWORD_H
#define SX_PASSWORD_H

#include <stdbool.h>
#include <stddef.h>

#include "run.h"

typedef enum
{
    SX_PASSWORD_RIGHT = 0,
    SX_PASSWORD_WRONG,
    SX_PASSWORD_NO_USER,   /* USERS.JSON does not name the user: to be told as WRONG is */
    SX_PASSWORD_NONE,      /* the user has no password, and the text is empty: he may log in */
    SX_PASSWORD_WORD_ONLY, /* right by SINTRAN's word, there is no hash: he must choose a password
                            * (sx_password_change) before he is let in */
    SX_PASSWORD_ERROR      /* no USERS.JSON, a bad value in it, no kernel: the log says it */
} SxPasswordAnswer;

/**
 * @brief Is the typed text the user's password? Takes the same time whatever the answer is.
 * @param r The runner.
 * @param user The user, any case.
 * @param text The text. The caller wipes it (sx_password_wipe).
 * @return The answer.
 */
SxPasswordAnswer sx_password_check(SxRunner *r, const char *user, const char *text);

/** @brief Does the user have no password? Asks the kernel thread; no hash. false when not known. */
bool sx_password_is_none(SxRunner *r, const char *user);

/**
 * @brief Change a password. Stored only when the values are still what old was checked against.
 * @param r The runner.
 * @param user The user.
 * @param old His present password; "" when he has none.
 * @param text The new one; "" for none.
 * @param why Gets why it was refused; never holds a text.
 * @param whyn Room in why.
 * @return 0; -1 when refused.
 */
int sx_password_change(SxRunner *r, const char *user, const char *old, const char *text,
                       char *why, size_t whyn);

/** @brief Overwrite a text in a way the compiler keeps. */
void sx_password_wipe(void *p, size_t size);

/* The function that checks a password text against a user's hash: mon_password_check, unless a
 * test puts its own in front of it (test_password.c sees when a hash begins and ends). NULL puts
 * mon_password_check back. Set it before any check runs. */
struct MonPasswordValues;
typedef int (*SxPasswordCheckFn)(const char *text, const struct MonPasswordValues *v);
void sx_password_set_check_fn(SxPasswordCheckFn fn);

#endif /* SX_PASSWORD_H */
