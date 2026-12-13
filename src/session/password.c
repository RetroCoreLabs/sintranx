/*
 * password.c - the check and the change of a user's password (see password.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "password.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "kernel.h"
#include "mon_password.h"

/* The check of a text against a user's hash: ndmonlib's, or the one a test put in front of it
 * (sx_password_set_check_fn). Set before any check runs. */
static SxPasswordCheckFn s_check_fn = mon_password_check;

void sx_password_set_check_fn(SxPasswordCheckFn fn)
{
    s_check_fn = (fn != NULL) ? fn : mon_password_check;
}

/* A value no text is checked against: the hash is worked out, its answer is not used. */
#define NOBODY                                                                                   \
    "pbkdf2-sha256:600000:00000000000000000000000000000000:"                                     \
    "0000000000000000000000000000000000000000000000000000000000000000"

typedef struct
{
    const char *user;
    const MonPasswordValues *now; /* store: the new values */
    MonPasswordValues values;     /* read: the user's; store: what they must still be */
    char why[256];
} ValuesJob;

static int read_call(void *arg)
{
    ValuesJob *j = arg;
    return mon_password_read(j->user, &j->values, j->why, sizeof j->why);
}

static int store_call(void *arg)
{
    ValuesJob *j = arg;
    return mon_password_store(j->user, &j->values, j->now, j->why, sizeof j->why);
}

/* The user's values: MON_PASSWORD_, MON_PASSWORD_NO_FILE when there is no kernel to ask. */
static int read_values(SxRunner *r, ValuesJob *j)
{
    int rc = MON_PASSWORD_NO_FILE;
    if (r == NULL || j->user == NULL ||
        sx_kernel_call(sx_runner_kernel(r), read_call, j, &rc) != 0)
    {
        (void)snprintf(j->why, sizeof j->why, "no SINTRAN core");
        return MON_PASSWORD_NO_FILE;
    }
    return rc;
}

/* The answer for values that were read. A hash is worked out in every case, so that the time
 * does not tell whether there is such a user or what kind of value he has. */
static SxPasswordAnswer answer_for(const ValuesJob *j, int read_rc, const char *text)
{
    MonPasswordValues nobody = {.has_hash = true, .hash = NOBODY};
    const bool slow = read_rc == MON_PASSWORD_OK && j->values.has_hash &&
                      strlen(text) <= MON_PASSWORD_TEXT_MAX;
    const int rc = s_check_fn(text, slow ? &j->values : &nobody);
    if (read_rc == MON_PASSWORD_NO_USER)
    {
        return SX_PASSWORD_NO_USER;
    }
    if (read_rc != MON_PASSWORD_OK)
    {
        SDL_Log("password check: %s", j->why);
        return SX_PASSWORD_ERROR;
    }
    if (mon_password_is_none(&j->values))
    {
        return (text[0] == '\0') ? SX_PASSWORD_NONE : SX_PASSWORD_WRONG;
    }
    switch (slow ? rc : s_check_fn(text, &j->values))
    {
    case MON_PASSWORD_WORD_DIFFERS:
        SDL_Log("user %s: the SINTRAN password word in USERS.JSON is of another text than the "
                "password",
                j->user);
        return SX_PASSWORD_RIGHT;
    case MON_PASSWORD_OK:
        return SX_PASSWORD_RIGHT;
    case MON_PASSWORD_WORD_ONLY:
        return SX_PASSWORD_WORD_ONLY;
    case MON_PASSWORD_BAD_VALUE:
        return SX_PASSWORD_ERROR;
    default:
        return SX_PASSWORD_WRONG;
    }
}

SxPasswordAnswer sx_password_check(SxRunner *r, const char *user, const char *text)
{
    ValuesJob j = {.user = user};
    const int rc = read_values(r, &j);
    const SxPasswordAnswer answer = answer_for(&j, rc, (text != NULL) ? text : "");
    mon_password_wipe(&j.values, sizeof j.values);
    return answer;
}

bool sx_password_is_none(SxRunner *r, const char *user)
{
    ValuesJob j = {.user = user};
    const bool none = read_values(r, &j) == MON_PASSWORD_OK && mon_password_is_none(&j.values);
    mon_password_wipe(&j.values, sizeof j.values);
    return none;
}

int sx_password_change(SxRunner *r, const char *user, const char *old, const char *text,
                       char *why, size_t whyn)
{
    ValuesJob j = {.user = user};
    const int rc = read_values(r, &j);
    const SxPasswordAnswer answer = answer_for(&j, rc, old);
    MonPasswordValues now;
    memset(&now, 0, sizeof now);
    int made = MON_PASSWORD_WRONG;
    if (answer == SX_PASSWORD_RIGHT || answer == SX_PASSWORD_NONE ||
        answer == SX_PASSWORD_WORD_ONLY)
    {
        made = mon_password_make(text, &now);
        j.now = &now;
        (void)snprintf(j.why, sizeof j.why, "%s", mon_password_text(made));
        if (made == MON_PASSWORD_OK &&
            sx_kernel_call(sx_runner_kernel(r), store_call, &j, &made) != 0)
        {
            made = MON_PASSWORD_NOT_WRITTEN;
        }
        (void)snprintf(why, whyn, "Not changed: %s.", j.why);
    }
    else
    {
        (void)snprintf(why, whyn, "Not changed: the old password is wrong.");
    }
    mon_password_wipe(&j.values, sizeof j.values);
    mon_password_wipe(&now, sizeof now);
    return (made == MON_PASSWORD_OK) ? 0 : -1;
}

void sx_password_wipe(void *p, size_t size)
{
    mon_password_wipe(p, size);
}
