/*
 * test_services.c - unit tests for the service manager (services/services.h) with a fake service.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "initial_commands.h"
#include "kernel.h"
#include "mon_batch.h"
#include "mon_session.h"
#include "run.h"
#include "services.h"
#include "tasks.h"
#include "sx_files.h"
#include "test.h"

/* A fake service: counts its starts and stops, keeps the last text, may refuse to start. */
typedef struct
{
    int starts;
    int stops;
    bool refuse;
    const char *refuse_text; /* the refusal; NULL: "the port is taken" */
    size_t users;
    char text[64];
} Fake;

static int fake_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    Fake *f = ctx;
    if (f->refuse)
    {
        (void)snprintf(why, whyn, "%s",
                       (f->refuse_text != NULL) ? f->refuse_text : "the port is taken");
        return -1;
    }
    f->starts++;
    (void)snprintf(where, wheren, "127.0.0.1:2222");
    return 0;
}

static void fake_stop(void *ctx, const char *text)
{
    Fake *f = ctx;
    f->stops++;
    (void)snprintf(f->text, sizeof f->text, "%s", text);
}

static size_t fake_users(void *ctx, char *names, size_t size)
{
    const Fake *f = ctx;
    (void)snprintf(names, size, "%s", (f->users > 0) ? "LANE1 over ssh, GUEST over ssh" : "");
    return f->users;
}

/* The text of the task list's row after the service group's heading. */
static void service_row(SxTasks *t, char *out, size_t n)
{
    enum
    {
        ROWS = 20,
        COLS = 80
    };
    static char grid[ROWS][COLS];
    const int rows = sx_tasks_format(t, SX_TASKS_ALL_SESSIONS, "", &grid[0][0], ROWS, COLS);
    out[0] = '\0';
    for (int r = 0; r + 1 < rows; r++)
    {
        if (strncmp(grid[r], "Services", 8) == 0)
        {
            int len = COLS;
            while (len > 0 && grid[r + 1][len - 1] == ' ')
            {
                len--;
            }
            (void)snprintf(out, n, "%.*s", len, grid[r + 1]);
            return;
        }
    }
}

static void test_service_record(void)
{
    char why[128];
    SxServiceRecord r = {.name = "SSH", .what = "ssh server", .start = SX_SERVICE_BOOT};
    CHECK(sx_service_record_check(&r, why, sizeof why) == 0);
    (void)snprintf(r.name, sizeof r.name, "ssh");
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1 && strstr(why, "A to Z") != NULL);
    (void)snprintf(r.name, sizeof r.name, "%s", "");
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1);
    (void)snprintf(r.name, sizeof r.name, "SSH");
    r.what[0] = '\0';
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1);
    (void)snprintf(r.what, sizeof r.what, "ssh server");
    r.start = (SxServiceStart)7;
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1);
    CHECK(sx_service_record_check(NULL, why, sizeof why) == -1);
}

/* BOOT starts at boot, MANUAL does not; the row is there while stopped too. */
static void test_service_boot(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    SxServices *s = sx_services_create(t);
    Fake a = {.starts = 0};
    Fake b = {.starts = 0};
    char why[128];
    char row[96];
    const SxServiceOps oa = {fake_start, fake_stop, fake_users, &a};
    const SxServiceOps ob = {fake_start, fake_stop, NULL, &b};
    const SxServiceRecord ra = {.name = "SSH", .what = "ssh server", .start = SX_SERVICE_BOOT};
    const SxServiceRecord rb = {
        .name = "PRINT", .what = "print server", .start = SX_SERVICE_MANUAL};
    CHECK(sx_services_add(s, &ra, &oa, why, sizeof why) == 0);
    CHECK(sx_services_add(s, &ra, &oa, why, sizeof why) == -1); /* the name is there */
    CHECK(sx_services_add(s, &rb, &ob, why, sizeof why) == 0);
    service_row(t, row, sizeof row);
    CHECK(strstr(row, "ssh server") != NULL && strstr(row, "stopped") != NULL);
    CHECK(sx_services_boot(s) == 1);
    CHECK(a.starts == 1 && b.starts == 0);
    SxServiceState st = SX_SERVICE_STOPPED;
    CHECK(sx_services_state(s, "SSH", &st) == 0 && st == SX_SERVICE_RUNNING);
    CHECK(sx_services_state(s, "NONE", &st) == -1);
    service_row(t, row, sizeof row);
    CHECK(strstr(row, "running 127.0.0.1:2222") != NULL);
    char list[256];
    CHECK(sx_services_list(s, list, sizeof list) == 2);
    CHECK(strstr(list, "SSH running boot 127.0.0.1:2222\n") != NULL);
    CHECK(strstr(list, "PRINT stopped manual\n") != NULL);
    sx_services_destroy(s);
    sx_tasks_destroy(t);
}

/* Only SYSTEM stops and starts; a stop is in two steps; the users are told the text. */
static void test_service_stop_start(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    SxServices *s = sx_services_create(t);
    Fake a = {.users = 2};
    char why[128];
    char row[96];
    const SxServiceOps oa = {fake_start, fake_stop, fake_users, &a};
    const SxServiceRecord ra = {.name = "SSH", .what = "ssh server", .start = SX_SERVICE_MANUAL};
    CHECK(sx_services_add(s, &ra, &oa, why, sizeof why) == 0);
    CHECK(sx_services_boot(s) == 0 && a.starts == 0);
    CHECK(sx_services_start(s, "SSH", "GUEST", why, sizeof why) == -1);
    CHECK(strstr(why, "SYSTEM") != NULL && a.starts == 0);
    CHECK(sx_services_start(s, "SSH", "system", why, sizeof why) == 0 && a.starts == 1);
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == -1); /* runs already */
    char names[128];
    CHECK(sx_services_users(s, "SSH", names, sizeof names) == 2);
    CHECK(strcmp(names, "LANE1 over ssh, GUEST over ssh") == 0);
    CHECK(sx_services_stop_begin(s, "SSH", "GUEST", why, sizeof why) == -1);
    CHECK(sx_services_stop_begin(s, "SSH", "SYSTEM", why, sizeof why) == 0);
    SxServiceState st = SX_SERVICE_STOPPED;
    CHECK(sx_services_state(s, "SSH", &st) == 0 && st == SX_SERVICE_STOPPING);
    service_row(t, row, sizeof row);
    CHECK(strstr(row, "stopping") != NULL);
    CHECK(sx_services_stop_begin(s, "SSH", "SYSTEM", why, sizeof why) == -1); /* once */
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == -1);      /* not yet */
    sx_services_stop_run(s, "SSH", "\r\nThe ssh server is stopping.\r\n");
    CHECK(a.stops == 1 && strcmp(a.text, "\r\nThe ssh server is stopping.\r\n") == 0);
    CHECK(sx_services_state(s, "SSH", &st) == 0 && st == SX_SERVICE_STOPPED);
    sx_services_stop_run(s, "SSH", "x"); /* not stopping: nothing */
    CHECK(a.stops == 1);
    service_row(t, row, sizeof row);
    CHECK(strstr(row, "stopped") != NULL);
    a.refuse = true;
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == -1);
    CHECK(strstr(why, "the port is taken") != NULL);
    CHECK(sx_services_state(s, "SSH", &st) == 0 && st == SX_SERVICE_STOPPED);
    /* The ssh server's longest refusal (net/ssh.c, a port below 1024) is kept whole: the end of
     * it names the port to choose instead. */
    a.refuse_text = "port 22 on 127.0.0.1 needs extra rights: on Linux a port below 1024 may only "
                    "be opened by root or a program given the right to (CAP_NET_BIND_SERVICE); "
                    "choose a port of 1024 or above, such as 2222";
    char problem[1024] = "";
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == -1);
    CHECK(sx_services_problem(s, "SSH", problem, sizeof problem) == 0 &&
          strstr(problem, "such as 2222") != NULL);
    a.refuse_text = NULL;
    a.refuse = false;
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == 0 && a.starts == 2);
    CHECK(sx_services_stop_begin(s, "SSH", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "SSH", "");
    sx_services_destroy(s);
    sx_tasks_destroy(t);
}

/* BUGS S64: a service that ends by itself shows stopped, keeps why, and can be started again; its
 * stop function is not called (it has stopped already). */
static void test_service_ended(void)
{
    SxTasks *t = sx_tasks_create(NULL);
    SxServices *s = sx_services_create(t);
    Fake a = {0};
    char why[128];
    char row[96];
    const SxServiceOps oa = {fake_start, fake_stop, NULL, &a};
    const SxServiceRecord ra = {.name = "FASERV", .what = "file server",
                                .start = SX_SERVICE_MANUAL};
    CHECK(sx_services_add(s, &ra, &oa, why, sizeof why) == 0);
    CHECK(sx_services_ended(s, "FASERV", "x") == -1); /* not running */
    CHECK(sx_services_ended(s, "NONE", "x") == -1);
    CHECK(sx_services_start(s, "FASERV", "SYSTEM", why, sizeof why) == 0);
    CHECK(sx_services_ended(s, "FASERV", "directory walk not built") == 0);
    SxServiceState st = SX_SERVICE_RUNNING;
    CHECK(sx_services_state(s, "FASERV", &st) == 0 && st == SX_SERVICE_STOPPED);
    CHECK(a.stops == 0);
    service_row(t, row, sizeof row);
    CHECK(strstr(row, "stopped") != NULL);
    char problem[128] = "";
    CHECK(sx_services_problem(s, "FASERV", problem, sizeof problem) == 0 &&
          strcmp(problem, "directory walk not built") == 0);
    char list[256];
    CHECK(sx_services_list(s, list, sizeof list) == 1);
    CHECK(strstr(list, "FASERV stopped manual ended: directory walk not built") != NULL);
    CHECK(sx_services_ended(s, "FASERV", "again") == -1); /* once */
    CHECK(sx_services_start(s, "FASERV", "SYSTEM", why, sizeof why) == 0 && a.starts == 2);
    CHECK(sx_services_problem(s, "FASERV", problem, sizeof problem) == 0 && problem[0] == '\0');
    CHECK(sx_services_stop_begin(s, "FASERV", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "FASERV", "");
    CHECK(a.stops == 1);
    sx_services_destroy(s);
    sx_tasks_destroy(t);
}

/* ---- AFTER: order, rings, missing, stop with dependants ---- */

/* The order fakes start and stop in: each start and stop writes its name here. */
static char s_order[128];

typedef struct
{
    const char *name;
    int starts;
    int stops;
} Ordered;

static int ordered_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    Ordered *o = ctx;
    (void)why;
    (void)whyn;
    o->starts++;
    (void)snprintf(s_order + strlen(s_order), sizeof s_order - strlen(s_order), "+%s", o->name);
    where[0] = (wheren > 0) ? '\0' : where[0];
    return 0;
}

static void ordered_stop(void *ctx, const char *text)
{
    Ordered *o = ctx;
    (void)text;
    o->stops++;
    (void)snprintf(s_order + strlen(s_order), sizeof s_order - strlen(s_order), "-%s", o->name);
}

/* Add a service named name, with start and the AFTER list (NULL-ended). */
static void add_ordered(SxServices *s, Ordered *o, const char *name, SxServiceStart start,
                        const char *const *after)
{
    char why[160];
    SxServiceRecord r = {.start = start};
    (void)snprintf(r.name, sizeof r.name, "%s", name);
    (void)snprintf(r.what, sizeof r.what, "%s server", name);
    for (size_t i = 0; after != NULL && after[i] != NULL; i++)
    {
        (void)snprintf(r.after[i], sizeof r.after[i], "%s", after[i]);
        r.after_count = i + 1;
    }
    o->name = name;
    const SxServiceOps ops = {ordered_start, ordered_stop, NULL, o};
    CHECK(sx_services_add(s, &r, &ops, why, sizeof why) == 0);
}

/* AFTER names are checked in the record: a bad one, itself, twice. */
static void test_service_record_after(void)
{
    char why[160];
    SxServiceRecord r = {.name = "A", .what = "a", .start = SX_SERVICE_DISABLED};
    CHECK(sx_service_record_check(&r, why, sizeof why) == 0);
    (void)snprintf(r.after[0], sizeof r.after[0], "B");
    r.after_count = 1;
    CHECK(sx_service_record_check(&r, why, sizeof why) == 0);
    (void)snprintf(r.after[1], sizeof r.after[1], "A");
    r.after_count = 2;
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1 && strstr(why, "itself") != NULL);
    (void)snprintf(r.after[1], sizeof r.after[1], "B");
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1 && strstr(why, "twice") != NULL);
    (void)snprintf(r.after[1], sizeof r.after[1], "b-1");
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1);
    r.after_count = SX_SERVICE_AFTER_MAX + 1;
    CHECK(sx_service_record_check(&r, why, sizeof why) == -1);
}

/* Boot: AFTER first, by name; a ring, a missing and a DISABLED AFTER refused by name. */
static void test_service_boot_order(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[8];
    memset(o, 0, sizeof o);
    s_order[0] = '\0';
    static const char *const AFTER_B[] = {"B", NULL};
    static const char *const AFTER_D[] = {"D", NULL};
    static const char *const AFTER_F[] = {"F", NULL};
    static const char *const AFTER_E[] = {"E", NULL};
    static const char *const AFTER_H[] = {"H", NULL};
    add_ordered(s, &o[0], "A", SX_SERVICE_BOOT, AFTER_B);
    add_ordered(s, &o[1], "B", SX_SERVICE_MANUAL, NULL);
    add_ordered(s, &o[2], "C", SX_SERVICE_BOOT, AFTER_D); /* D is not there */
    add_ordered(s, &o[3], "E", SX_SERVICE_BOOT, AFTER_F);
    add_ordered(s, &o[4], "F", SX_SERVICE_BOOT, AFTER_E); /* a ring E -> F -> E */
    add_ordered(s, &o[5], "G", SX_SERVICE_BOOT, AFTER_H);
    add_ordered(s, &o[6], "H", SX_SERVICE_DISABLED, NULL);
    CHECK(sx_services_boot(s) == 2);
    CHECK(strcmp(s_order, "+B+A") == 0);
    char why[256];
    CHECK(sx_services_problem(s, "C", why, sizeof why) == 0 && strstr(why, "D") != NULL &&
          strstr(why, "not there") != NULL);
    CHECK(sx_services_problem(s, "E", why, sizeof why) == 0 && strstr(why, "ring") != NULL &&
          strstr(why, "E -> F -> E") != NULL);
    CHECK(sx_services_problem(s, "F", why, sizeof why) == 0 && strstr(why, "F -> E -> F") != NULL);
    CHECK(sx_services_problem(s, "G", why, sizeof why) == 0 && strstr(why, "H") != NULL &&
          strstr(why, "disabled") != NULL);
    CHECK(sx_services_problem(s, "A", why, sizeof why) == 0 && why[0] == '\0');
    CHECK(o[2].starts == 0 && o[3].starts == 0 && o[4].starts == 0 && o[5].starts == 0);
    char list[1024];
    CHECK(sx_services_list(s, list, sizeof list) == 7);
    CHECK(strstr(list, "A running boot after=B\n") != NULL);
    CHECK(strstr(list, "H stopped disabled\n") != NULL);
    CHECK(strstr(list, "C stopped boot after=D refused: ") != NULL);
    /* By hand: a DISABLED service is refused; the ring still is. */
    CHECK(sx_services_start(s, "H", "SYSTEM", why, sizeof why) == -1 &&
          strstr(why, "disabled") != NULL);
    CHECK(sx_services_start(s, "E", "SYSTEM", why, sizeof why) == -1 && strstr(why, "ring"));
    sx_services_destroy(s);
}

/* A start by hand starts its stopped AFTER services first; boot_once starts a MANUAL one. */
static void test_service_start_after(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[3];
    memset(o, 0, sizeof o);
    s_order[0] = '\0';
    static const char *const AFTER_B[] = {"B", NULL};
    static const char *const AFTER_C[] = {"C", NULL};
    add_ordered(s, &o[0], "A", SX_SERVICE_MANUAL, AFTER_B);
    add_ordered(s, &o[1], "B", SX_SERVICE_MANUAL, AFTER_C);
    add_ordered(s, &o[2], "C", SX_SERVICE_MANUAL, NULL);
    char why[256];
    CHECK(sx_services_start(s, "A", "SYSTEM", why, sizeof why) == 0);
    CHECK(strcmp(s_order, "+C+B+A") == 0);
    SxServices *s2 = sx_services_create(NULL);
    Ordered p = {0};
    add_ordered(s2, &p, "SSH", SX_SERVICE_MANUAL, NULL);
    CHECK(sx_services_boot_once(s2, "NONE", why, sizeof why) == -1);
    CHECK(sx_services_boot_once(s2, "SSH", why, sizeof why) == 0);
    CHECK(sx_services_boot(s2) == 1 && p.starts == 1);
    sx_services_stop_run(s, "A", NULL);
    sx_services_destroy(s2);
    CHECK(sx_services_stop_begin(s, "C", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "C", NULL);
    sx_services_destroy(s);
}

/* --start-service: a MANUAL or BOOT service starts for this run with its AFTERs first and its
 * record unchanged; an unknown or DISABLED one, or one whose AFTER is DISABLED, is refused by
 * name and never starts. */
static void test_service_start_option(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[5];
    memset(o, 0, sizeof o);
    s_order[0] = '\0';
    static const char *const AFTER_B[] = {"B", NULL};
    static const char *const AFTER_D[] = {"D", NULL};
    add_ordered(s, &o[0], "A", SX_SERVICE_MANUAL, AFTER_B);
    add_ordered(s, &o[1], "B", SX_SERVICE_MANUAL, NULL);
    add_ordered(s, &o[2], "C", SX_SERVICE_MANUAL, AFTER_D);
    add_ordered(s, &o[3], "D", SX_SERVICE_DISABLED, NULL);
    add_ordered(s, &o[4], "E", SX_SERVICE_DISABLED, NULL);
    char why[256] = "";
    CHECK(sx_services_boot_once(s, "NOPE", why, sizeof why) == -1 &&
          strstr(why, "NOPE") != NULL && strstr(why, "no service") != NULL);
    CHECK(sx_services_boot_once(s, "E", why, sizeof why) == -1 && strstr(why, "E") != NULL &&
          strstr(why, "disabled") != NULL);
    CHECK(sx_services_boot_once(s, "C", why, sizeof why) == -1 && strstr(why, "D") != NULL &&
          strstr(why, "disabled") != NULL);
    CHECK(sx_services_boot_once(s, "A", why, sizeof why) == 0);
    CHECK(sx_services_boot(s) == 2 && strcmp(s_order, "+B+A") == 0);
    CHECK(o[2].starts == 0 && o[3].starts == 0 && o[4].starts == 0);
    SxServiceRecord r;
    CHECK(sx_services_record_at(s, 0, &r) == 0 && r.start == SX_SERVICE_MANUAL);
    CHECK(sx_services_record_at(s, 4, &r) == 0 && r.start == SX_SERVICE_DISABLED);
    CHECK(sx_services_stop_begin(s, "B", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "B", NULL);
    sx_services_destroy(s);
}

/* The command line: --start-service=NAME again and again, --ssh as --start-service=SSH (and
 * --ssh-port, --ssh-address, which start it too); small letters are capitals; a bad name is
 * refused by name; a name given twice is kept once. */
/* Run sx_services_options on a line given as one text, words split at spaces (main's argv is
 * not const, so the words are copied into room of their own). */
static int options_of(const char *line, char names[][SX_SERVICE_NAME_MAX + 1], size_t *n,
                      char *why, size_t whyn)
{
    static char words[8][40];
    char *argv[8];
    int argc = 0;
    const char *p = line;
    while (*p != '\0' && argc < 8)
    {
        size_t len = 0;
        while (p[len] != '\0' && p[len] != ' ')
        {
            len++;
        }
        (void)snprintf(words[argc], sizeof words[0], "%.*s", (int)len, p);
        argv[argc] = words[argc];
        argc++;
        p += (p[len] == ' ') ? len + 1 : len;
    }
    return sx_services_options(argc, argv, names, SX_SERVICES_MAX, n, why, whyn);
}

static void test_service_options(void)
{
    char names[SX_SERVICES_MAX][SX_SERVICE_NAME_MAX + 1];
    size_t n = 99;
    char why[256] = "";
    CHECK(options_of("sintranx --root x", names, &n, why, sizeof why) == 0 && n == 0);
    CHECK(options_of("sintranx --start-service=print --user SYSTEM --start-service=NET "
                     "--start-service=PRINT", names, &n, why, sizeof why) == 0 && n == 2);
    CHECK(strcmp(names[0], "PRINT") == 0 && strcmp(names[1], "NET") == 0);
    CHECK(options_of("sintranx --ssh --start-service=ssh", names, &n, why, sizeof why) == 0 &&
          n == 1 && strcmp(names[0], "SSH") == 0);
    CHECK(options_of("sintranx --ssh-port 2223", names, &n, why, sizeof why) == 0 && n == 1 &&
          strcmp(names[0], "SSH") == 0);
    CHECK(options_of("sintranx --start-service=", names, &n, why, sizeof why) == -1 &&
          strstr(why, "--start-service") != NULL);
    CHECK(options_of("sintranx --start-service=TOOLONGNAME", names, &n, why, sizeof why) == -1 &&
          strstr(why, "TOOLONGNAME") != NULL);
    CHECK(options_of("sintranx --start-service=A-B", names, &n, why, sizeof why) == -1 &&
          strstr(why, "A-B") != NULL);
    CHECK(options_of("sintranx --start-service SSH", names, &n, why, sizeof why) == -1);
    CHECK(strstr(sx_services_options_help(), "--start-service=NAME") != NULL &&
          strstr(sx_services_options_help(), "--ssh") != NULL);
}

/* A stop stops the services that depend on it first, also through others. */
static void test_service_stop_dependants(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[4];
    memset(o, 0, sizeof o);
    static const char *const AFTER_B[] = {"B", NULL};
    static const char *const AFTER_A[] = {"A", NULL};
    add_ordered(s, &o[0], "A", SX_SERVICE_BOOT, AFTER_B);
    add_ordered(s, &o[1], "B", SX_SERVICE_BOOT, NULL);
    add_ordered(s, &o[2], "C", SX_SERVICE_BOOT, AFTER_A);
    add_ordered(s, &o[3], "D", SX_SERVICE_BOOT, NULL);
    CHECK(sx_services_boot(s) == 4);
    char names[128];
    CHECK(sx_services_dependants(s, "B", names, sizeof names) == 2);
    CHECK(strcmp(names, "A, C") == 0);
    CHECK(sx_services_dependants(s, "D", names, sizeof names) == 0 && names[0] == '\0');
    char why[160];
    s_order[0] = '\0';
    CHECK(sx_services_stop_begin(s, "B", "SYSTEM", why, sizeof why) == 0);
    SxServiceState st = SX_SERVICE_RUNNING;
    CHECK(sx_services_state(s, "C", &st) == 0 && st == SX_SERVICE_STOPPING);
    CHECK(sx_services_state(s, "D", &st) == 0 && st == SX_SERVICE_RUNNING);
    sx_services_stop_run(s, "B", NULL);
    CHECK(strcmp(s_order, "-C-A-B") == 0);
    CHECK(sx_services_state(s, "A", &st) == 0 && st == SX_SERVICE_STOPPED);
    CHECK(sx_services_stop_begin(s, "D", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "D", NULL);
    sx_services_destroy(s);
}

/* A fake store: keeps the last record saved, or refuses. */
typedef struct
{
    int saves;
    bool refuse;
    SxServiceRecord last;
} Store;

static int store_save(void *ctx, const SxServiceRecord *r, char *why, size_t whyn)
{
    Store *st = ctx;
    if (st->refuse)
    {
        (void)snprintf(why, whyn, "the disc is full");
        return -1;
    }
    st->saves++;
    st->last = *r;
    return 0;
}

/* Start mode and AFTER changed by SYSTEM, saved; a ring and a missing name refused. */
static void test_service_set(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[2];
    memset(o, 0, sizeof o);
    add_ordered(s, &o[0], "A", SX_SERVICE_MANUAL, NULL);
    add_ordered(s, &o[1], "B", SX_SERVICE_MANUAL, NULL);
    char why[256];
    CHECK(sx_services_set_start(s, "A", "SYSTEM", SX_SERVICE_BOOT, why, sizeof why) == -1);
    Store st = {0};
    const SxServiceStore store = {store_save, &st};
    sx_services_set_store(s, &store);
    CHECK(sx_services_set_start(s, "A", "GUEST", SX_SERVICE_BOOT, why, sizeof why) == -1);
    CHECK(sx_services_set_start(s, "X", "SYSTEM", SX_SERVICE_BOOT, why, sizeof why) == -1);
    CHECK(sx_services_set_start(s, "A", "SYSTEM", SX_SERVICE_DISABLED, why, sizeof why) == 0);
    CHECK(st.saves == 1 && st.last.start == SX_SERVICE_DISABLED && strcmp(st.last.name, "A") == 0);
    SxServiceRecord r;
    CHECK(sx_services_record_at(s, 0, &r) == 0 && r.start == SX_SERVICE_DISABLED);
    CHECK(sx_services_record_at(s, 2, &r) == -1);
    CHECK(sx_services_set_after(s, "A", "SYSTEM", " b ", why, sizeof why) == 0);
    CHECK(st.saves == 2 && st.last.after_count == 1 && strcmp(st.last.after[0], "B") == 0);
    CHECK(sx_services_set_after(s, "B", "SYSTEM", "A", why, sizeof why) == -1);
    CHECK(strstr(why, "ring") != NULL && strstr(why, "B -> A -> B") != NULL && st.saves == 2);
    CHECK(sx_services_set_after(s, "B", "SYSTEM", "NOPE", why, sizeof why) == -1);
    CHECK(strstr(why, "NOPE") != NULL);
    CHECK(sx_services_set_after(s, "B", "SYSTEM", "A,,", why, sizeof why) == -1);
    st.refuse = true;
    CHECK(sx_services_set_start(s, "B", "SYSTEM", SX_SERVICE_BOOT, why, sizeof why) == -1);
    CHECK(strstr(why, "the disc is full") != NULL);
    CHECK(sx_services_record_at(s, 1, &r) == 0 && r.start == SX_SERVICE_MANUAL);
    CHECK(sx_services_set_after(s, "A", "SYSTEM", "", why, sizeof why) == -1);
    CHECK(sx_services_record_at(s, 0, &r) == 0 && r.after_count == 1);
    st.refuse = false;
    CHECK(sx_services_set_after(s, "A", "SYSTEM", "", why, sizeof why) == 0);
    CHECK(st.last.after_count == 0);
    CHECK(strcmp(sx_service_start_word(SX_SERVICE_DISABLED), "disabled") == 0);
    sx_services_destroy(s);
}

/* Settings: named parameters and a comment, changed by SYSTEM only, saved; a bad name or value
 * refused, an empty value takes the parameter away; the record read back by name. */
static void test_service_settings(void)
{
    SxServices *s = sx_services_create(NULL);
    Ordered o[1];
    memset(o, 0, sizeof o);
    add_ordered(s, &o[0], "A", SX_SERVICE_MANUAL, NULL);
    Store st = {0};
    const SxServiceStore store = {store_save, &st};
    sx_services_set_store(s, &store);
    char why[256];
    CHECK(sx_services_set_param(s, "A", "GUEST", "port", "2222", why, sizeof why) == -1);
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "port", "2222", why, sizeof why) == 0);
    CHECK(st.saves == 1 && strcmp(sx_service_param(&st.last, "port"), "2222") == 0);
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "address", "127.0.0.1", why, sizeof why) == 0);
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "PORT", "22", why, sizeof why) == 0);
    SxServiceRecord r;
    CHECK(sx_services_record(s, "A", &r) == 0 && r.param_count == 2);
    CHECK(strcmp(sx_service_param(&r, "port"), "22") == 0); /* names in small letters */
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "bad name", "1", why, sizeof why) == -1);
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "x", "a\nb", why, sizeof why) == -1);
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "address", "", why, sizeof why) == 0);
    CHECK(sx_services_record(s, "A", &r) == 0 && r.param_count == 1);
    CHECK(sx_service_param(&r, "address") == NULL);
    CHECK(sx_services_set_comment(s, "A", "SYSTEM", "for the lab", why, sizeof why) == 0);
    CHECK(strcmp(st.last.comment, "for the lab") == 0);
    CHECK(sx_services_set_comment(s, "A", "GUEST", "x", why, sizeof why) == -1);
    CHECK(sx_services_record(s, "NOPE", &r) == -1);
    st.refuse = true;
    CHECK(sx_services_set_param(s, "A", "SYSTEM", "port", "1", why, sizeof why) == -1);
    CHECK(sx_services_record(s, "A", &r) == 0 && strcmp(sx_service_param(&r, "port"), "22") == 0);
    sx_services_destroy(s);
}

/* ---- The initial commands at boot (initial_commands.h): the lane-2 pack's four lines ---- */

typedef struct
{
    size_t count;
    bool batch1;
    bool batch2;
    bool device_set;
    uint16_t device;
    bool
        inlog1; /* batch process 1 started by the initial commands (ndmonlib MonSystem.batch_inlog) */
    bool running; /* ndmonlib still holds the initial commands as running */
    char first[MON_INITIAL_LEN];
} InitialSeen;

/* On the kernel thread: what ndmonlib holds after the boot's initial commands. */
static int initial_seen_call(void *arg)
{
    InitialSeen *v = arg;
    v->count = mon_initial_commands_count();
    v->batch1 = mon_batch_running(1);
    v->batch2 = mon_batch_running(2);
    v->device_set = mon_error_device_get(&v->device);
    v->inlog1 = mon_system()->batch_inlog[0];
    v->running = mon_system()->initial_running;
    const char *first = mon_initial_commands_at(0);
    (void)snprintf(v->first, sizeof v->first, "%s", (first != NULL) ? first : "");
    return 0;
}

static void test_initial_commands(void)
{
    char dir[SX_TEMP_DIR_MAX];
    char path[128];
    char why[512] = "";
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxinit") == 0);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL &&
          fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n", f) >=
              0 &&
          fclose(f) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0700) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    size_t done = 99;
    size_t total = 99;
    /* No file: no initial commands, nothing carried out. */
    CHECK(sx_initial_commands_run(r, NULL, &done, &total) == 0 && done == 0 && total == 0);
    /* The lane-2 pack's list (LIST-INITIAL-COMMANDS, nd-lang
     * docs/measurements/batch-and-initial-commands-lane2-2026-12-09.md), with CR LF ends. */
    (void)snprintf(path, sizeof path, "%s/SINTRANX", dir);
    /* sx_core_start makes it already (core.c, SINTRANX/settings). */
    CHECK(sx_mkdir(path, 0700) == 0 || errno == EEXIST);
    (void)snprintf(path, sizeof path, "%s/%s", dir, SX_INITIAL_COMMANDS_FILE);
    f = fopen(path, "w");
    CHECK(f != NULL &&
          fputs("ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0\r\nSET-ERROR-DEVICE 1\r\n\r\nBATCH\r\n"
                "APPEND-BATCH 1 (SYSTEM)LOAD-MODE:BATC SYSTEM-OUTPUT-1\r\n",
                f) >= 0 &&
          fclose(f) == 0);
    CHECK(sx_initial_commands_run(r, NULL, &done, &total) == 0);
    /* ENTER-DIRECTORY of the main pack is carried out (the root folder is it; nothing printed, as at lane 2's
     * boot: host/sx_discs.c, ndmonlib BUGS M153); APPEND-BATCH is not built: refused by name (BUGS S41). */
    CHECK(total == 4 && done == 3);
    InitialSeen seen;
    memset(&seen, 0, sizeof seen);
    int rc = -1;
    CHECK(sx_kernel_call(k, initial_seen_call, &seen, &rc) == 0 && rc == 0);
    CHECK(seen.count == 4 && strcmp(seen.first, "ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0") == 0);
    CHECK(seen.batch1 && !seen.batch2); /* batch process 1: WHO-IS-ON's 670 SYSTEM */
    /* The BATCH among the initial commands started process 1 as the boot's (its TERMINAL-STATUS row shows OUT OF,
     * lane 2 TSB4; ndmonlib mon_initial_commands_set_running), and the flag is off after the last line. */
    CHECK(seen.inlog1 && !seen.running);
    CHECK(seen.device_set && seen.device == 1u);
    /* A line too long for ndmonlib's list: nothing carried out. */
    f = fopen(path, "w");
    CHECK(f != NULL && fprintf(f, "BATCH\n%0*d\n", MON_INITIAL_LEN, 0) > 0 && fclose(f) == 0);
    CHECK(sx_initial_commands_run(r, NULL, &done, &total) == -1 && done == 0);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)sx_tree_remove(dir);
}

/* What real SINTRAN III prints on terminal 1 at boot for initial commands, measured on lane 2
 * (nd-lang docs/measurements/initial-command-fails-lane2-2026-12-10.md, boot 1 and boot 2): each
 * line's own text, no echo, no number, without the last CR LF the form typed at @ has before the
 * prompt; a SET-ERROR-DEVICE that works prints nothing. The texts go to the console given. */
static void test_initial_commands_console(void)
{
    char dir[SX_TEMP_DIR_MAX];
    char path[128];
    char why[512] = "";
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxinic") == 0);
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL &&
          fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n", f) >=
              0 &&
          fclose(f) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0700) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    (void)snprintf(path, sizeof path, "%s/SINTRANX", dir);
    CHECK(sx_mkdir(path, 0700) == 0 || errno == EEXIST);
    (void)snprintf(path, sizeof path, "%s/%s", dir, SX_INITIAL_COMMANDS_FILE);
    /* Boot 1's lines that sintranx carries out or refuses as SINTRAN does, in boot 1's order;
     * BATCH is left out here: the batch process it starts stays in ndmonlib for the next test
     * (its text is in test_initial_boot_text). */
    f = fopen(path, "w");
    CHECK(f != NULL &&
          fputs("XYZZY-NONE\r\nSET-ERROR-DEVICE 1\r\nRT XYZ\r\n", f) >= 0 &&
          fclose(f) == 0);
    SxConsole *con = sx_console_create();
    CHECK(con != NULL);
    size_t done = 99;
    size_t total = 99;
    CHECK(sx_initial_commands_run(r, con, &done, &total) == 0);
    CHECK(total == 3 && done == 2); /* RT XYZ is carried out: ndmonlib prints its refusal */
    char out[512];
    uint64_t all = 0;
    const size_t n = sx_console_output_since(con, 0, out, sizeof out - 1, &all);
    out[n] = '\0';
    static const char WANT[] = "\"XYZZY-NONE\"\r\nNO SUCH FILE NAME\r\n"
                               "\r\nILLEGAL PARAMETER\r\n";
    if (n != sizeof WANT - 1 || memcmp(out, WANT, n) != 0)
    {
        printf("    console: %zu bytes:", n);
        for (size_t i = 0; i < n; i++)
        {
            printf(" %02X", (unsigned)(unsigned char)out[i]);
        }
        printf("\n");
    }
    CHECK(n == sizeof WANT - 1 && memcmp(out, WANT, n) == 0);
    /* The console is the caller's: the run leaves it to the caller (a window shows it later). */
    sx_console_destroy(con);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)sx_tree_remove(dir);
}

/* The boot form of each text measured on lane 2 (initial-command-fails-lane2-2026-12-10.md table). */
static void test_initial_boot_text(void)
{
    static const struct
    {
        const char *typed; /* the line typed at @: its text after the echo, before the @ */
        const char *boot;  /* the same line as an initial command */
    } ROWS[] = {
        {"\"XYZZY-NONE\"\r\nNO SUCH FILE NAME\r\n\r\n", "\"XYZZY-NONE\"\r\nNO SUCH FILE NAME\r\n"},
        {"\r\nILLEGAL PARAMETER\r\n\r\n", "\r\nILLEGAL PARAMETER\r\n"},
        {"\r\nUNIT OCCUPIED\r\n", "\r\nUNIT OCCUPIED\r\n"},
        {"\r\n", ""},
        {"\r\nBATCH NUMBER =      1\r\n", "\r\nBATCH NUMBER =      1\r\n"},
    };
    for (size_t i = 0; i < sizeof ROWS / sizeof ROWS[0]; i++)
    {
        const size_t n = sx_initial_commands_boot_text(ROWS[i].typed, strlen(ROWS[i].typed));
        CHECK(n == strlen(ROWS[i].boot) && memcmp(ROWS[i].typed, ROWS[i].boot, n) == 0);
    }
    CHECK(sx_initial_commands_boot_text(NULL, 4) == 0);
}

const TestCase services_tests[] = {
    {"initial_boot_text", test_initial_boot_text},
    {"initial_commands_console", test_initial_commands_console},
    {"service_settings", test_service_settings},
    {"service_record", test_service_record},
    {"service_boot", test_service_boot},
    {"service_stop_start", test_service_stop_start},
    {"service_ended", test_service_ended},
    {"service_record_after", test_service_record_after},
    {"service_boot_order", test_service_boot_order},
    {"service_start_after", test_service_start_after},
    {"service_stop_dependants", test_service_stop_dependants},
    {"service_set", test_service_set},
    {"service_start_option", test_service_start_option},
    {"service_options", test_service_options},
    {"initial_commands", test_initial_commands},
    {NULL, NULL},
};
