/*
 * test_snx.c - the .snx subsystem (subsys/snx/snx.h): WebAssembly programs whose monitor calls
 * go through the door snx.mon_call to ndmonlib.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Test data in tests/data/snx (README.md there): hand-made modules (.wat source beside each
 * .snx, made by make-test-snx.sh) and three of nd-lang's tutorial programs built as .snx, with
 * the bytes nd-lang's node runner (tools/snx/run-snx.cjs) printed for each (.out).
 */
#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "kernel.h"
#include "proc.h"
#include "run.h"
#include "tasks.h"
#include "test.h"
#include "wincall.h"

/* A SINTRAN root, a runner and one terminal session for SYSTEM. */
typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxWinService *w;
    SxTasks *tasks;
    SxProcTable *t;
    SxConsole *c;
    SxSession *s;
} Snx;

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static void up(Snx *x)
{
    memset(x, 0, sizeof *x);
    (void)snprintf(x->dir, sizeof x->dir, "/tmp/sxsnxXXXXXX");
    CHECK(mkdtemp(x->dir) != NULL);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", x->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                    "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9}]}\n",
                    f);
        (void)fclose(f);
    }
    x->k = sx_kernel_start();
    CHECK(sx_core_start(x->k, x->dir) == 0);
    char why[512] = "";
    x->r = sx_runner_create(x->k, x->dir, why, sizeof why);
    if (x->r == NULL)
    {
        printf("runner: %s\n", why);
    }
    CHECK(x->r != NULL);
    x->w = sx_win_create();
    x->tasks = sx_tasks_create(NULL);
    x->t = sx_procs_create(x->w, x->tasks, NULL);
    sx_runner_set_procs(x->r, x->t);
    x->c = sx_console_create();
    x->s = sx_session_create(x->r, x->c, "SYSTEM", 0);
}

static void down(Snx *x)
{
    sx_session_destroy(x->r, x->s);
    sx_console_destroy(x->c);
    sx_runner_destroy(x->r);
    CHECK(sx_procs_count(x->t) == 0);
    sx_procs_destroy(x->t);
    sx_tasks_destroy(x->tasks);
    sx_win_destroy(x->w);
    CHECK(sx_core_stop(x->k) == 0);
    sx_kernel_stop(x->k);
    (void)nftw(x->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* The path of a test data file. */
static const char *data(const char *name)
{
    static char path[1024];
    const char *src = getenv("SX_TEST_SRC");
    (void)snprintf(path, sizeof path, "%s/tests/data/snx/%s", (src != NULL) ? src : ".", name);
    return path;
}

/* Every byte the program wrote to the console, exactly as written, as a C string. */
static void screen_text(SxConsole *c, char *out, size_t outn)
{
    const size_t n = sx_console_output_since(c, 0, out, outn - 1, NULL);
    out[n] = '\0';
}

/* Runs one test module; returns sx_run_program's answer, the screen in screen, the stop text in
 * msg. */
static int run_one(const char *name, char *screen, size_t screenn, char *msg, size_t msgn)
{
    Snx x;
    up(&x);
    msg[0] = '\0';
    const int rc = sx_run_program(x.r, x.s, data(name), "", msg, msgn);
    screen_text(x.c, screen, screenn);
    down(&x);
    return rc;
}

/* OUTBT (2B) to device 1 writes H and I; OUTBT to device 99, no such device, answers K set with
 * an error code above 0, and the module writes E for it; MON 0B ends the program. */
static void test_snx_hello(void)
{
    char screen[4096];
    char msg[1024];
    const int rc = run_one("HELLO.snx", screen, sizeof screen, msg, sizeof msg);
    if (rc != 0 || strcmp(screen, "HIE") != 0)
    {
        printf("rc %d msg [%s] screen [%s]\n", rc, msg, screen);
    }
    CHECK(rc == 0);
    CHECK(strcmp(screen, "HIE") == 0);
}

/* _start returning ends the program as MON 0B does. */
static void test_snx_start_returns(void)
{
    char screen[4096];
    char msg[1024];
    const int rc = run_one("RETURNS.snx", screen, sizeof screen, msg, sizeof msg);
    CHECK(rc == 0);
    CHECK(strcmp(screen, "H") == 0);
}

/* A trap ends the program with the trap named. */
static void test_snx_trap(void)
{
    char screen[4096];
    char msg[1024];
    CHECK(run_one("TRAPS.snx", screen, sizeof screen, msg, sizeof msg) != 0);
    if (strstr(msg, "trapped") == NULL)
    {
        printf("msg [%s]\n", msg);
    }
    CHECK(strstr(msg, "trapped") != NULL);
}

/* The door's stops by name: an unknown call, an address outside memory, a call ndmonlib knows
 * but has not built (161B InString), a call record whose header size is below 16. */
static void test_snx_door_stops(void)
{
    static const struct
    {
        const char *file;
        const char *text;
    } CASES[] = {{"UNKNOWN.snx", "MON 777B: not a monitor call SINTRAN III has (door answer -1)"},
                 {"OUTSIDE.snx", "outside the program's memory (door answer -2)"},
                 {"NOTBUILT.snx", "MON 161B (INSTR): known, but not built in ndmonlib (door answer -3)"},
                 {"SHORTHDR.snx", "header size 8, below 16 (door answer -2)"}};
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++)
    {
        char screen[4096];
        char msg[1024];
        const int rc = run_one(CASES[i].file, screen, sizeof screen, msg, sizeof msg);
        if (rc == 0 || strstr(msg, CASES[i].text) == NULL)
        {
            printf("%s: rc %d msg [%s]\n", CASES[i].file, rc, msg);
        }
        CHECK(rc != 0);
        CHECK(strstr(msg, CASES[i].text) != NULL);
    }
}

/* A module without the snx.version section (snx-format.md B.2: required) is refused by name. */
static void test_snx_no_version(void)
{
    char screen[4096];
    char msg[1024];
    CHECK(run_one("NOVERSION.snx", screen, sizeof screen, msg, sizeof msg) != 0);
    if (strstr(msg, "not a .snx program") == NULL)
    {
        printf("msg [%s]\n", msg);
    }
    CHECK(strstr(msg, "not a .snx program") != NULL);
    CHECK(screen[0] == '\0');
}

/* nd-lang's tutorial programs as .snx: the console got exactly the bytes nd-lang's node runner
 * printed (the .out file: the bytes of 2B to device 1), byte for byte. */
static void test_snx_tutorial(void)
{
    static const char *const NAMES[] = {"T0201", "T0501", "T0701"};
    for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
    {
        char file[64];
        (void)snprintf(file, sizeof file, "%s.out", NAMES[i]);
        FILE *f = fopen(data(file), "rb");
        CHECK(f != NULL);
        if (f == NULL)
        {
            continue;
        }
        static char want[8192];
        const size_t n = fread(want, 1, sizeof want - 1, f);
        (void)fclose(f);
        want[n] = '\0';
        (void)snprintf(file, sizeof file, "%s.snx", NAMES[i]);
        static char screen[8192];
        char msg[1024];
        const int rc = run_one(file, screen, sizeof screen, msg, sizeof msg);
        if (rc != 0 || strcmp(screen, want) != 0)
        {
            printf("%s: rc %d msg [%s]\nscreen [%s]\nwant   [%s]\n", NAMES[i], rc, msg, screen,
                   want);
        }
        CHECK(rc == 0);
        CHECK(strcmp(screen, want) == 0);
    }
}

/* NAME:SNX is found in SYSTEM's folder as any typed program name is (ndmonlib
 * mon_command_program), and the .snx subsystem runs it. */
static void test_snx_by_name(void)
{
    Snx x;
    up(&x);
    char dst[700];
    (void)snprintf(dst, sizeof dst, "%s/SYSTEM", x.dir);
    (void)sx_mkdir(dst, 0755);
    (void)snprintf(dst, sizeof dst, "%s/SYSTEM/HELLO.SNX", x.dir);
    FILE *in = fopen(data("HELLO.snx"), "rb");
    FILE *out = fopen(dst, "wb");
    CHECK(in != NULL && out != NULL);
    if (in != NULL && out != NULL)
    {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        {
            (void)fwrite(buf, 1, n, out);
        }
    }
    if (in != NULL)
    {
        (void)fclose(in);
    }
    if (out != NULL)
    {
        (void)fclose(out);
    }
    char path[1024] = "";
    const char *args = NULL;
    char why[512] = "";
    const int found = sx_session_program(x.r, x.s, "HELLO:SNX", path, sizeof path, &args, why,
                                         sizeof why);
    if (found != 1)
    {
        printf("found %d why [%s]\n", found, why);
    }
    CHECK(found == 1);
    if (found == 1)
    {
        char msg[1024] = "";
        CHECK(sx_run_program(x.r, x.s, path, args, msg, sizeof msg) == 0);
        char screen[4096];
        screen_text(x.c, screen, sizeof screen);
        CHECK(strcmp(screen, "HIE") == 0);
    }
    down(&x);
}

/* A call record with header size 24: the newer words are skipped, the CALL block is at
 * record + 24. */
static void test_snx_long_header(void)
{
    char screen[4096];
    char msg[1024];
    const int rc = run_one("LONGHDR.snx", screen, sizeof screen, msg, sizeof msg);
    if (rc != 0 || strcmp(screen, "H") != 0)
    {
        printf("rc %d msg [%s] screen [%s]\n", rc, msg, screen);
    }
    CHECK(rc == 0);
    CHECK(strcmp(screen, "H") == 0);
}

/* After a call the record holds K in the flags word and the final W1: an error answer sets bit 0
 * and W1 = the error code (K); a good call clears the flags word (k). */
static void test_snx_k_and_w1(void)
{
    char screen[4096];
    char msg[1024];
    const int rc = run_one("KFLAG.snx", screen, sizeof screen, msg, sizeof msg);
    if (rc != 0 || strcmp(screen, "Kk") != 0)
    {
        printf("rc %d msg [%s] screen [%s]\n", rc, msg, screen);
    }
    CHECK(rc == 0);
    CHECK(strcmp(screen, "Kk") == 0);
}

/* Typed keys for a program that runs on another thread. */
typedef struct
{
    Snx *x;
    const char *path;
    int rc;
    char msg[1024];
    SDL_AtomicInt done;
} ReadRun;

static int read_run(void *arg)
{
    ReadRun *rr = arg;
    rr->rc = sx_run_program(rr->x->r, rr->x->s, rr->path, "", rr->msg, sizeof rr->msg);
    SDL_SetAtomicInt(&rr->done, 1);
    return 0;
}

/* BUGS S38, S40: 1B INBT on device 0 gives its byte in W1 through the call record. The first
 * read is the CR of the empty command line; then the program waits for a typed line (ndmonlib
 * mon_feed_typed_line) and echoes it between < and >. */
static void test_snx_read_device0(void)
{
    Snx x;
    up(&x);
    ReadRun rr;
    memset(&rr, 0, sizeof rr);
    rr.x = &x;
    rr.path = data("READ0.snx");
    SDL_Thread *th = SDL_CreateThread(read_run, "read0", &rr);
    CHECK(th != NULL);
    /* Wait until the program waits for a key, then type the line. */
    for (int i = 0; i < 500 && sx_console_key_waits(x.c) == 0; i++)
    {
        SDL_Delay(10);
    }
    CHECK(sx_console_key_waits(x.c) != 0);
    CHECK(sx_console_put_key(x.c, 'A') == 0);
    CHECK(sx_console_put_key(x.c, 'B') == 0);
    CHECK(sx_console_put_key(x.c, 015) == 0);
    for (int i = 0; i < 1000 && SDL_GetAtomicInt(&rr.done) == 0; i++)
    {
        SDL_Delay(10);
    }
    char screen[4096];
    screen_text(x.c, screen, sizeof screen);
    if (SDL_GetAtomicInt(&rr.done) == 0)
    {
        /* Still waiting: the stop flag of a test run is ESCAPE on the terminal. */
        printf("READ0 did not end; screen [%s]\n", screen);
        CHECK(SDL_GetAtomicInt(&rr.done) != 0);
        (void)sx_console_put_key(x.c, 033);
    }
    SDL_WaitThread(th, NULL);
    if (rr.rc != 0 || strstr(screen, "AB>") == NULL || screen[0] != '<' || strchr(screen, '!') != NULL)
    {
        printf("rc %d msg [%s] screen [%s]\n", rr.rc, rr.msg, screen);
    }
    CHECK(rr.rc == 0);
    CHECK(screen[0] == '<');
    CHECK(strchr(screen, '!') == NULL);
    CHECK(strstr(screen, "AB>") != NULL);
    down(&x);
}

const TestCase snx_tests[] = {
    {"snx_long_header", test_snx_long_header},
    {"snx_k_and_w1", test_snx_k_and_w1},
    {"snx_read_device0", test_snx_read_device0},
    {"snx_hello", test_snx_hello},
    {"snx_start_returns", test_snx_start_returns},
    {"snx_trap", test_snx_trap},
    {"snx_door_stops", test_snx_door_stops},
    {"snx_no_version", test_snx_no_version},
    {"snx_tutorial", test_snx_tutorial},
    {"snx_by_name", test_snx_by_name},
    {NULL, NULL},
};
