/*
 * test_password.c - unit tests for the password check and change (session/password.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw, mkdtemp */
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "core.h"
#include "kernel.h"
#include "mon_password.h"
#include "password.h"
#include "run.h"
#include "test.h"

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
} World;

/* HASHA to HASHD have a hash of one round, so that a check of theirs is quick (valgrind): AF, ORANGE,
 * TIGER42, SECRET (secret folded). SLOW has SECRET with the 600000 rounds of a new one. All from
 * Python's hashlib. Every other user's check takes the full time (password.h).
 * WORD has the word of AF (1116B) only; BARE no password; BAD a value of the wrong form. */
static void world_up(World *w)
{
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxpwXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    char path[64];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", w->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                "{\"name\":\"BARE\",\"directory_index\":0,\"user_index\":1},"
                "{\"name\":\"WORD\",\"directory_index\":0,\"user_index\":2,\"ndfs.password\":590},"
                "{\"name\":\"HASHA\",\"directory_index\":0,\"user_index\":4,\"password\":"
                "\"pbkdf2-sha256:1:000102030405060708090a0b0c0d0e0f:"
                "bcdea92d43d4ae94adcdc546b50c65da81794373253c26df1a28a0e3f00a82aa\"},"
                "{\"name\":\"HASHB\",\"directory_index\":0,\"user_index\":5,\"password\":"
                "\"pbkdf2-sha256:1:000102030405060708090a0b0c0d0e0f:"
                "1eca6e0c6527f72ebb29157566191ee4b77f05cb3f3c15c02b745b80662109ca\"},"
                "{\"name\":\"HASHC\",\"directory_index\":0,\"user_index\":6,\"password\":"
                "\"pbkdf2-sha256:1:000102030405060708090a0b0c0d0e0f:"
                "5620db15815b624abfdb4774d4f918becfdc606f80a4e929602a211fb435009b\"},"
                "{\"name\":\"HASHD\",\"directory_index\":0,\"user_index\":7,\"password\":"
                "\"pbkdf2-sha256:1:000102030405060708090a0b0c0d0e0f:"
                "fa53ea0852618199b0679d3970f759368ecc8e041c43fc6c68b1efedb3e3ec0f\"},"
                "{\"name\":\"SLOW\",\"directory_index\":0,\"user_index\":8,\"password\":"
                "\"pbkdf2-sha256:600000:000102030405060708090a0b0c0d0e0f:"
                "88a8111f5af88fc78b86d9d188be9b09b0168b1c60eef4b1b0ce38bf3df95304\"},"
                "{\"name\":\"BAD\",\"directory_index\":0,\"user_index\":3,\"password\":\"x\"}]}\n",
                f);
    CHECK(fclose(f) == 0);
    w->k = sx_kernel_start();
    CHECK(sx_core_start(w->k, w->dir) == 0);
    char why[512] = "";
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static void world_down(World *w)
{
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 8, FTW_DEPTH | FTW_PHYS);
}

static int change(World *w, const char *user, const char *old, const char *text)
{
    char why[256] = "";
    const int rc = sx_password_change(w->r, user, old, text, why, sizeof why);
    CHECK((rc == 0) || (why[0] != '\0'));
    CHECK(text[0] == '\0' || rc == 0 || strstr(why, text) == NULL);
    return rc;
}

/* The words of plan-sessions.md section 8, one password after the other. */
static void test_password_words(void)
{
    CHECK(mon_password_word("AF") == 590 && mon_password_word("@N") == 590);
    CHECK(mon_password_word("secret") == 0x6D2A && mon_password_word("ORANGE") == 0x382A);
    World w;
    world_up(&w);
    static const char *const TEXTS[] = {"AF", "ORANGE", "TIGER42", "secret"};
    static const char *const USERS[] = {"HASHA", "HASHB", "HASHC", "hashd"};
    for (int i = 0; i < 4; i++)
    {
        CHECK(sx_password_check(w.r, USERS[i], TEXTS[i]) == SX_PASSWORD_RIGHT);
        CHECK(sx_password_check(w.r, USERS[i], TEXTS[(i + 1) % 4]) == SX_PASSWORD_WRONG);
        CHECK(sx_password_check(w.r, USERS[i], "") == SX_PASSWORD_WRONG);
    }
    CHECK(sx_password_check(w.r, "HASHB", "orange") == SX_PASSWORD_RIGHT);
    CHECK(sx_password_check(w.r, "HASHA", "@N") == SX_PASSWORD_WRONG); /* AF's word, not its hash */
    CHECK(change(&w, "HASHB", "APPLE", "X") == -1);
    CHECK(change(&w, "HASHB", "ORANGE", "") == 0); /* no password from now on */
    CHECK(sx_password_is_none(w.r, "HASHB") && !sx_password_is_none(w.r, "HASHA"));
    world_down(&w);
}

static void test_password_kinds(void)
{
    World w;
    world_up(&w);
    CHECK(sx_password_check(w.r, "BARE", "") == SX_PASSWORD_NONE);
    CHECK(sx_password_check(w.r, "BARE", "X") == SX_PASSWORD_WRONG);
    CHECK(sx_password_check(w.r, "NOBODY", "") == SX_PASSWORD_NO_USER);
    CHECK(sx_password_check(w.r, "BAD", "X") == SX_PASSWORD_ERROR);
    CHECK(sx_password_check(w.r, "BAD", "") == SX_PASSWORD_ERROR);
    CHECK(sx_password_check(NULL, "BARE", "") == SX_PASSWORD_ERROR);
    CHECK(sx_password_check(w.r, "WORD", "AG") == SX_PASSWORD_WRONG);
    CHECK(sx_password_check(w.r, "WORD", "@N") == SX_PASSWORD_WORD_ONLY);
    CHECK(sx_password_check(w.r, "WORD", "af") == SX_PASSWORD_WORD_ONLY);
    char longer[MON_PASSWORD_TEXT_MAX + 2];
    memset(longer, 'A', sizeof longer);
    longer[sizeof longer - 1] = '\0';
    CHECK(sx_password_check(w.r, "HASHA", longer) == SX_PASSWORD_WRONG);
    CHECK(sx_password_check(w.r, "WORD", longer) == SX_PASSWORD_WRONG);
    CHECK(change(&w, "WORD", "", "NEW") == -1);
    CHECK(change(&w, "WORD", "AF", "AF") == 0); /* the same one may be chosen */
    CHECK(sx_password_check(w.r, "WORD", "AF") == SX_PASSWORD_RIGHT);
    CHECK(sx_password_check(w.r, "WORD", "@N") == SX_PASSWORD_WRONG);
    CHECK(change(&w, "NOBODY", "", "X") == -1);
    CHECK(sx_password_is_none(w.r, "SYSTEM") && !sx_password_is_none(w.r, "NOBODY"));
    world_down(&w);
}

/* The order of events around one hash. The linker sends every call of mon_password_check to
 * __wrap_mon_password_check (--wrap in CMakeLists.txt); with a gate set it says when the hash has
 * begun, and does not end before a call to the kernel thread has been answered. */
typedef struct
{
    World *w;
    SDL_Semaphore *begun;    /* the hash has begun, or the check ended without one */
    SDL_Semaphore *answered; /* the call made meanwhile has its answer */
    SDL_AtomicInt entered;
    SDL_AtomicInt ended;     /* the hash has ended */
    SDL_AtomicInt on_kernel; /* the hash ran on the kernel thread */
    SxPasswordAnswer answer;
} Gate;

static SDL_AtomicInt s_gate_on;
static Gate *s_gate; /* set before s_gate_on is */

int __real_mon_password_check(const char *text, const MonPasswordValues *v);
int __wrap_mon_password_check(const char *text, const MonPasswordValues *v);

int __wrap_mon_password_check(const char *text, const MonPasswordValues *v)
{
    if (!SDL_CompareAndSwapAtomicInt(&s_gate_on, 1, 0))
    {
        return __real_mon_password_check(text, v);
    }
    Gate *g = s_gate;
    const bool on_kernel = sx_kernel_is_current(g->w->k);
    SDL_SetAtomicInt(&g->entered, 1);
    SDL_SetAtomicInt(&g->on_kernel, on_kernel ? 1 : 0);
    SDL_SignalSemaphore(g->begun);
    const int rc = __real_mon_password_check(text, v);
    if (!on_kernel) /* the kernel thread cannot answer while it waits here */
    {
        SDL_WaitSemaphore(g->answered);
    }
    SDL_SetAtomicInt(&g->ended, 1);
    return rc;
}

static int SDLCALL check_thread(void *arg)
{
    Gate *g = arg;
    g->answer = sx_password_check(g->w->r, "SLOW", "SOMETHING");
    SDL_SignalSemaphore(g->begun);
    return 0;
}

/* The kernel thread answers while a check is running: a call made after the hash has begun is
 * answered before the hash ends. */
static void test_password_meanwhile(void)
{
    World w;
    world_up(&w);
    Gate g = {.w = &w, .begun = SDL_CreateSemaphore(0), .answered = SDL_CreateSemaphore(0)};
    CHECK(g.begun != NULL && g.answered != NULL);
    s_gate = &g;
    SDL_SetAtomicInt(&s_gate_on, 1);
    SDL_Thread *t = SDL_CreateThread(check_thread, "check", &g);
    CHECK(t != NULL);
    SDL_WaitSemaphore(g.begun);
    CHECK(SDL_GetAtomicInt(&g.entered) == 1);
    CHECK(sx_password_is_none(w.r, "BARE")); /* ndmonlib, on the kernel thread */
    CHECK(SDL_GetAtomicInt(&g.ended) == 0);
    SDL_SignalSemaphore(g.answered);
    SDL_WaitThread(t, NULL);
    CHECK(SDL_GetAtomicInt(&g.ended) == 1 && SDL_GetAtomicInt(&g.on_kernel) == 0);
    CHECK(g.answer == SX_PASSWORD_WRONG);
    SDL_SetAtomicInt(&s_gate_on, 0);
    s_gate = NULL;
    SDL_DestroySemaphore(g.begun);
    SDL_DestroySemaphore(g.answered);
    world_down(&w);
}

/* The check takes as long for a name that is not there as for one with a password. The times are
 * printed. */
static void test_password_threads(void)
{
    World w;
    world_up(&w);
    const Uint64 t0 = SDL_GetTicksNS();
    CHECK(sx_password_check(w.r, "SLOW", "SECRET") == SX_PASSWORD_RIGHT);
    const Uint64 t1 = SDL_GetTicksNS();
    CHECK(sx_password_check(w.r, "NOBODY", "SECRET") == SX_PASSWORD_NO_USER);
    const Uint64 t2 = SDL_GetTicksNS();
    printf("password check: %.0f ms, unknown user %.0f ms\n", (double)(t1 - t0) / 1e6,
           (double)(t2 - t1) / 1e6);
    CHECK((t2 - t1) > (t1 - t0) / 4 && (t1 - t0) > (t2 - t1) / 4);
    world_down(&w);
}

const TestCase password_tests[] = {
    {"password_words", test_password_words},
    {"password_kinds", test_password_kinds},
    {"password_meanwhile", test_password_meanwhile},
    {"password_threads", test_password_threads},
    {NULL, NULL},
};
