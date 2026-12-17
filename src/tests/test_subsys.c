/*
 * test_subsys.c - unit tests for the subsystems (subsys/subsys.h): the registry, programs on
 * it, and that only a subsystem's own folder includes its emulator's headers.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw */
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "native_programs.h"
#include "program.h"
#include "test.h"

/* ---- the registry ---- */

static char s_log[64]; /* what came up and went down, in order */

static void note(char c)
{
    const size_t n = strlen(s_log);
    if (n + 1 < sizeof s_log)
    {
        s_log[n] = c;
        s_log[n + 1] = '\0';
    }
}

static SxClaim claims_a(void *state, const char *path)
{
    (void)state;
    return (strstr(path, ".A") != NULL) ? SX_CLAIM_TYPE : SX_CLAIM_OTHER;
}

static SxClaim claims_b(void *state, const char *path)
{
    (void)state;
    return (strstr(path, ".B") != NULL) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static void *up_a(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    note('A');
    return &s_log[0];
}

static void *up_b(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    note('B');
    return &s_log[1];
}

static void *up_fails(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)snprintf(why, whyn, "no machine here");
    return NULL;
}

static void down(void *state)
{
    note((state == &s_log[0]) ? 'a' : 'b');
}

static void test_registry(void)
{
    static const SxSubsystem A = {
        .name = "A", .places = 1, .claims = claims_a, .bring_up = up_a, .take_down = down};
    static const SxSubsystem B = {
        .name = "B", .places = 1, .claims = claims_b, .bring_up = up_b, .take_down = down};
    static const SxSubsystem BAD = {
        .name = "C", .places = 1, .claims = claims_b, .bring_up = up_fails, .take_down = down};
    s_log[0] = '\0';
    char why[64] = "";
    SxSubsystems *ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_for(ss, "X.A", NULL) == NULL); /* none yet */
    CHECK(sx_subsystems_add(ss, &A, why, sizeof why) == 0);
    CHECK(sx_subsystems_add(ss, &B, why, sizeof why) == 0);
    CHECK(sx_subsystems_add(ss, &BAD, why, sizeof why) == -1);
    CHECK(strcmp(why, "no machine here") == 0);
    void *state = NULL;
    CHECK(sx_subsystems_for(ss, "X.B", &state) == &B && state == &s_log[1]);
    CHECK(sx_subsystems_for(ss, "X.A", &state) == &A && state == &s_log[0]);
    CHECK(sx_subsystems_for(ss, "X.C", NULL) == &A); /* nobody's type: the one that takes others */
    sx_subsystems_destroy(ss);
    CHECK(strcmp(s_log, "ABba") == 0); /* the one that failed has nothing to take down */
}

/* ---- programs on a subsystem with two machines ---- */

static SxProgramEnd run_until_stopped(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    while (__atomic_load_n(&p->stop, __ATOMIC_ACQUIRE) == 0)
    {
        SDL_Delay(1);
    }
    (void)snprintf(msg, msgn, "place %u %s", p->place, p->args);
    return (p->args[0] == 'e') ? SX_END_ENDED : SX_END_ABORTED;
}

static void stop_nothing(SxProgram *p)
{
    (void)p;
}

/* Wait up to two seconds for a program's state. */
static bool state_is(SxProcTable *t, uint32_t number, SxProcState state)
{
    SxProcInfo info = {.state = SX_PROC_STARTING};
    for (int i = 0; i < 2000; i++)
    {
        if (sx_proc_info(t, number, &info) == 0 && info.state == state)
        {
            return true;
        }
        SDL_Delay(1);
    }
    return false;
}

/* Two programs run, the third waits; when one ends the third gets its machine. Nobody waits for
 * the first two: the reap ends them. */
static void test_places(void)
{
    static const SxSubsystem TWO = {.name = "TWO",
                                    .places = 2,
                                    .claims = claims_a,
                                    .bring_up = up_a,
                                    .take_down = down,
                                    .run = run_until_stopped,
                                    .stop = stop_nothing};
    SxWinService *w = sx_win_create();
    SxLogins *logins = sx_logins_create();
    SxTasks *tasks = sx_tasks_create(logins);
    SxProcTable *t = sx_procs_create(w, tasks, logins);
    SxSubsystems *ss = sx_subsystems_create(NULL);
    char why[256] = "";
    const uint32_t login = sx_login_start(logins, "GUEST", SX_LOGIN_DESKTOP, why, sizeof why);
    CHECK(sx_subsystems_add(ss, &TWO, why, sizeof why) == 0);
    const SxProgramWhere free_run = {.user = "GUEST", .session = login};
    const SxProgramWhere waits = {.user = "GUEST", .session = login, .waits = true};
    CHECK(sx_program_start(ss, &free_run, "/x/P.A", "", why, sizeof why) == 0);
    CHECK(strstr(why, "no process table") != NULL);
    sx_subsystems_set_procs(ss, t);
    const uint32_t a = sx_program_start(ss, &free_run, "/x/P.A", "", why, sizeof why);
    const uint32_t b = sx_program_start(ss, &free_run, "/x/Q.A", "", why, sizeof why);
    CHECK(a != 0 && b != 0 && state_is(t, a, SX_PROC_RUNNING) && state_is(t, b, SX_PROC_RUNNING));
    const uint32_t c = sx_program_start(ss, &waits, "/x/R.A", "e", why, sizeof why);
    CHECK(c != 0 && state_is(t, c, SX_PROC_WAITING));
    SxProcInfo info;
    CHECK(sx_proc_info(t, c, &info) == 0 && strcmp(info.name, "R.A") == 0 && info.session == login);
    sx_programs_reap(ss, false);
    CHECK(sx_procs_count(t) == 3); /* nothing has finished */
    CHECK(sx_program_stop(ss, b) == 0 && state_is(t, b, SX_PROC_STOPPING));
    CHECK(state_is(t, c, SX_PROC_RUNNING));
    CHECK(sx_program_stop(ss, c) == 0);
    char msg[256] = "x";
    CHECK(sx_program_wait(ss, c, msg, sizeof msg) == SX_END_ENDED && msg[0] == '\0');
    CHECK(sx_program_wait(ss, c, msg, sizeof msg) == SX_END_NOT_LOADED); /* ended once */
    sx_programs_reap(ss, true);
    CHECK(sx_procs_count(t) == 0 && sx_tasks_count(tasks, SX_TASK_USER) == 0);
    CHECK(sx_login_set_ending(logins, login) == 0);
    CHECK(sx_program_start(ss, &free_run, "/x/P.A", "", why, sizeof why) == 0);
    CHECK(strstr(why, "the log-in session is ended") != NULL);
    sx_subsystems_destroy(ss);
    sx_procs_destroy(t);
    sx_tasks_destroy(tasks);
    sx_logins_destroy(logins);
    sx_win_destroy(w);
}

static int s_not_run;

static void count_not_run(void *state, SxProgram *p)
{
    (void)state;
    (void)p;
    s_not_run++;
}

/* A program stopped before it has its place never runs; the subsystem is told so on the
 * program's thread (SxSubsystem.not_run), once, and run is not called. The RT subsystem does its
 * end work there: without it, an ABORT that came before the new thread took its place waited for
 * ever (BUGS S101, test rt_programs on Windows). One place: the first program holds it, the second
 * waits and is stopped while it waits. */
static void test_stopped_before_place(void)
{
    static const SxSubsystem ONE = {.name = "ONE",
                                    .places = 1,
                                    .claims = claims_a,
                                    .bring_up = up_a,
                                    .take_down = down,
                                    .run = run_until_stopped,
                                    .stop = stop_nothing,
                                    .not_run = count_not_run};
    SxWinService *w = sx_win_create();
    SxLogins *logins = sx_logins_create();
    SxTasks *tasks = sx_tasks_create(logins);
    SxProcTable *t = sx_procs_create(w, tasks, logins);
    SxSubsystems *ss = sx_subsystems_create(NULL);
    char why[256] = "";
    const uint32_t login = sx_login_start(logins, "GUEST", SX_LOGIN_DESKTOP, why, sizeof why);
    CHECK(sx_subsystems_add(ss, &ONE, why, sizeof why) == 0);
    sx_subsystems_set_procs(ss, t);
    const SxProgramWhere waits = {.user = "GUEST", .session = login, .waits = true};
    s_not_run = 0;
    const uint32_t a = sx_program_start(ss, &waits, "/x/P.A", "e", why, sizeof why);
    CHECK(a != 0 && state_is(t, a, SX_PROC_RUNNING));
    const uint32_t b = sx_program_start(ss, &waits, "/x/Q.A", "e", why, sizeof why);
    CHECK(b != 0 && state_is(t, b, SX_PROC_WAITING));
    CHECK(sx_program_stop(ss, b) == 0);
    char msg[256] = "";
    CHECK(sx_program_wait(ss, b, msg, sizeof msg) == SX_END_ABORTED);
    CHECK(strcmp(msg, "aborted") == 0); /* not run_until_stopped's "place ..." */
    CHECK(s_not_run == 1);
    CHECK(sx_program_stop(ss, a) == 0);
    CHECK(sx_program_wait(ss, a, msg, sizeof msg) == SX_END_ENDED); /* run's own end ('e') */
    CHECK(s_not_run == 1); /* a program that ran is not told */
    sx_programs_reap(ss, true);
    sx_subsystems_destroy(ss);
    sx_procs_destroy(t);
    sx_tasks_destroy(tasks);
    sx_logins_destroy(logins);
    sx_win_destroy(w);
}

/* ---- native programs ---- */

static void *row_create(SxProgram *p, void *host)
{
    if (strcmp(p->args, "no") == 0)
    {
        return NULL;
    }
    (void)snprintf(p->name, sizeof p->name, "named");
    return host;
}

static void row_run(void *program, SxProgram *p)
{
    (void)program;
    while (__atomic_load_n(&p->stop, __ATOMIC_ACQUIRE) == 0)
    {
        SDL_Delay(1);
    }
}

static int s_destroyed;

static void row_destroy(void *program)
{
    (void)program;
    s_destroyed++;
}

static const SxNativeProgram ROW_RUN = {.name = "Runs",
                                        .what = "a test",
                                        .memory_size = 64,
                                        .most = 1,
                                        .create = row_create,
                                        .run = row_run,
                                        .destroy = row_destroy};
static const SxNativeProgram ROW_DESK = {.name = "Drawn",
                                         .what = "a test",
                                         .memory_size = 0,
                                         .most = 1,
                                         .create = row_create,
                                         .run = NULL,
                                         .destroy = row_destroy};

static const SxNativeProgram ROW_SYSTEM = {.name = "Whole",
                                           .what = "a test",
                                           .memory_size = 0,
                                           .most = 1,
                                           .system = true,
                                           .create = row_create,
                                           .run = NULL,
                                           .destroy = row_destroy};

static void check_drawn(SxSubsystems *ss, SxProcTable *t, int *host)
{
    const SxProgramWhere where = {.user = "GUEST"};
    char why[256] = "";
    SxProcInfo info;
    const uint32_t d = sx_program_start(ss, &where, "Drawn", "", why, sizeof why);
    CHECK(d != 0 && sx_native_instance(ss, d) == host);
    CHECK(!sx_native_is_system(ss, d));
    CHECK(sx_proc_info(t, d, &info) == 0 && info.state == SX_PROC_RUNNING);
    CHECK(strcmp(info.name, "named") == 0);
    CHECK(!sx_program_stopping(ss, d) && sx_program_stop(ss, d) == 0);
    CHECK(sx_program_stopping(ss, d));
    sx_programs_reap(ss, true); /* not touched: its window is still there */
    CHECK(sx_procs_count(t) == 1);
    CHECK(sx_program_closed(ss, d) == 0 && sx_program_closed(ss, d) == -1);
    CHECK(sx_procs_count(t) == 0 && s_destroyed == 2);
}

/* Started by name, stopped by number; one the desktop drives is ended by it; a .snx file and one
 * too many are refused by name. */
static void test_native(void)
{
    SxWinService *w = sx_win_create();
    SxTasks *tasks = sx_tasks_create(NULL);
    SxProcTable *t = sx_procs_create(w, tasks, NULL);
    SxSubsystems *ss = sx_subsystems_create(NULL);
    char why[256] = "";
    int host = 0;
    s_destroyed = 0;
    CHECK(sx_native_add(ss, &ROW_RUN, &host) == -1); /* no native subsystem yet */
    CHECK(sx_subsystems_add(ss, sx_native_subsystem(), why, sizeof why) == 0);
    sx_subsystems_set_procs(ss, t);
    CHECK(sx_native_add(ss, &ROW_RUN, &host) == 0 && sx_native_add(ss, &ROW_RUN, &host) == -1);
    CHECK(sx_native_add(ss, &ROW_DESK, &host) == 0);
    CHECK(sx_subsystems_know(ss, "/x/CHAT.SNX") && !sx_subsystems_know(ss, "/x/CHAT.PROG"));
    const SxProgramWhere where = {.user = "GUEST"};
    CHECK(sx_program_start(ss, &where, "/x/CHAT.snx", "", why, sizeof why) == 0);
    CHECK(strcmp(why, "CHAT.snx: native files: not in sintranx yet") == 0); /* no host path (BUGS S76) */
    CHECK(sx_program_start(ss, &where, "Runs", "no", why, sizeof why) == 0);
    const uint32_t a = sx_program_start(ss, &where, "Runs", "", why, sizeof why);
    CHECK(a != 0 && state_is(t, a, SX_PROC_RUNNING));
    CHECK(sx_program_start(ss, &where, "Runs", "", why, sizeof why) == 0);
    CHECK(strcmp(why, "Runs: 1 already running") == 0 && sx_procs_count(t) == 1);
    CHECK(sx_program_closed(ss, a) == -1); /* it has a thread */
    CHECK(sx_program_stop(ss, a) == 0);
    sx_programs_reap(ss, true);
    CHECK(sx_procs_count(t) == 0 && s_destroyed == 1);
    check_drawn(ss, t, &host);
    /* A row marked system (it changes the whole system): its windows wear the system band. */
    CHECK(sx_native_add(ss, &ROW_SYSTEM, &host) == 0);
    const uint32_t y = sx_program_start(ss, &where, "Whole", "", why, sizeof why);
    CHECK(y != 0 && sx_native_is_system(ss, y));
    CHECK(!sx_native_is_system(ss, 0) && !sx_native_is_system(ss, y + 1000));
    CHECK(sx_program_stop(ss, y) == 0 && sx_program_closed(ss, y) == 0);
    sx_subsystems_destroy(ss);
    sx_procs_destroy(t);
    sx_tasks_destroy(tasks);
    sx_win_destroy(w);
}

/* ---- the emulators' headers ---- */

#define NAMES_MAX 2048

typedef struct
{
    char names[NAMES_MAX][64];
    size_t count;
} Names;

static Names s_own;  /* the headers of sintranx and of ndmonlib */
static Names s_emu;  /* the headers of one emulator */
static Names *s_fill;
static const char *s_skip; /* a part of a path that is not looked at */

static bool has_name(const Names *n, const char *name)
{
    for (size_t i = 0; i < n->count; i++)
    {
        if (strcmp(n->names[i], name) == 0)
        {
            return true;
        }
    }
    return false;
}

static int add_header(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    const char *name = path + ftw->base;
    const size_t len = strlen(name);
    if (flag == FTW_F && len > 2 && strcmp(name + len - 2, ".h") == 0 && len < 64 &&
        (s_skip == NULL || strstr(path, s_skip) == NULL) && !has_name(s_fill, name))
    {
        CHECK(s_fill->count < NAMES_MAX);
        if (s_fill->count < NAMES_MAX)
        {
            (void)snprintf(s_fill->names[s_fill->count++], 64, "%s", name);
        }
    }
    return 0;
}

/* nftw over a folder; on failure prints the folder and the error, so a failed run says why
 * (BUGS S106: unit_subsys and memcheck_unit_subsys failed once with no reason printed). */
static bool walk(const char *dir, int (*fn)(const char *, const struct stat *, int, struct FTW *))
{
    errno = 0;
    const int rc = nftw(dir, fn, 32, FTW_PHYS);
    if (rc != 0)
    {
        printf("nftw %s: %d, errno %d (%s)\n", dir, rc, errno, strerror(errno));
    }
    return rc == 0;
}

/* fopen for reading; on failure prints the file and the error (BUGS S106). */
static FILE *open_source(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
    {
        printf("fopen %s: errno %d (%s)\n", path, errno, strerror(errno));
    }
    return f;
}

static void collect(Names *to, const char *src, const char *folder, const char *skip)
{
    char dir[1024];
    (void)snprintf(dir, sizeof dir, "%s/%s", src, folder);
    s_fill = to;
    s_skip = skip;
    CHECK(walk(dir, add_header));
}

static const char *s_owner;  /* "/subsys/nd100/": the folder that may include them */
static size_t s_files;       /* source files read */

/* One of sintranx's own source files: none of its includes is a header of the emulator. */
static int check_file(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)ftw;
    const size_t len = strlen(path);
    if (flag != FTW_F || len < 2 ||
        (strcmp(path + len - 2, ".c") != 0 && strcmp(path + len - 2, ".h") != 0) ||
        strstr(path, "/external/") != NULL || strstr(path, "/docs/") != NULL ||
        strstr(path, s_owner) != NULL)
    {
        return 0;
    }
    FILE *f = open_source(path);
    CHECK(f != NULL);
    if (f == NULL)
    {
        return 0;
    }
    s_files++;
    char line[512];
    while (fgets(line, sizeof line, f) != NULL)
    {
        char name[256];
        if (sscanf(line, " # include %*[\"<]%255[^\">]", name) != 1)
        {
            continue;
        }
        const char *slash = strrchr(name, '/');
        const char *base = (slash != NULL) ? slash + 1 : name;
        const bool bad = has_name(&s_emu, base) && !has_name(&s_own, base);
        if (bad)
        {
            printf("%s includes %s\n", path, name);
        }
        CHECK(!bad);
    }
    (void)fclose(f);
    return 0;
}

static void check_includes(const char *emulator, const char *owner)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    if (src == NULL)
    {
        return;
    }
    s_own.count = 0;
    s_emu.count = 0;
    collect(&s_own, src, ".", "/external/");
    collect(&s_own, src, "external/ndmonlib/include", NULL);
    collect(&s_emu, src, emulator, NULL);
    CHECK(s_own.count > 20 && s_emu.count > 20);
    s_owner = owner;
    s_files = 0;
    CHECK(walk(src, check_file));
    CHECK(s_files > 40);
}

/* Only subsys/nd100 includes nd100x. */
static void test_nd100_includes(void)
{
    check_includes("external/nd100x/src", "/subsys/nd100/");
}

/* Only subsys/nd500 includes nd500x. */
static void test_nd500_includes(void)
{
    check_includes("external/nd100x/external/nd500x/src", "/subsys/nd500/");
}

/* Nobody asks which kind a program is: SX_PROG_, the old lookup's kinds, is nowhere. */
static int check_kinds(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)ftw;
    const size_t len = strlen(path);
    if (flag != FTW_F || len < 2 ||
        (strcmp(path + len - 2, ".c") != 0 && strcmp(path + len - 2, ".h") != 0) ||
        strstr(path, "/external/") != NULL || strstr(path, "/tests/") != NULL)
    {
        return 0;
    }
    FILE *f = open_source(path);
    CHECK(f != NULL);
    char line[512];
    while (f != NULL && fgets(line, sizeof line, f) != NULL)
    {
        if (strstr(line, "SX_PROG_") != NULL)
        {
            printf("%s: %s", path, line);
            CHECK(false);
        }
    }
    if (f != NULL)
    {
        (void)fclose(f);
    }
    return 0;
}

static void test_no_kinds(void)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL && walk(src, check_kinds));
}

const TestCase subsys_tests[] = {
    {"subsys_registry", test_registry},
    {"subsys_places", test_places},
    {"subsys_stopped_before_place", test_stopped_before_place},
    {"subsys_native", test_native},
    {"subsys_nd100_includes", test_nd100_includes},
    {"subsys_nd500_includes", test_nd500_includes},
    {"subsys_no_kinds", test_no_kinds},
    {NULL, NULL},
};
