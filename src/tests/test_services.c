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
#include <stdio.h>
#include <string.h>

#include "services.h"
#include "tasks.h"
#include "test.h"

/* A fake service: counts its starts and stops, keeps the last text, may refuse to start. */
typedef struct
{
    int starts;
    int stops;
    bool refuse;
    size_t users;
    char text[64];
} Fake;

static int fake_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    Fake *f = ctx;
    if (f->refuse)
    {
        (void)snprintf(why, whyn, "the port is taken");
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
    a.refuse = false;
    CHECK(sx_services_start(s, "SSH", "SYSTEM", why, sizeof why) == 0 && a.starts == 2);
    CHECK(sx_services_stop_begin(s, "SSH", "SYSTEM", why, sizeof why) == 0);
    sx_services_stop_run(s, "SSH", "");
    sx_services_destroy(s);
    sx_tasks_destroy(t);
}

const TestCase services_tests[] = {
    {"service_record", test_service_record},
    {"service_boot", test_service_boot},
    {"service_stop_start", test_service_stop_start},
    {NULL, NULL},
};
