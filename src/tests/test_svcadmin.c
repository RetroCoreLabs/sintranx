/*
 * test_svcadmin.c - unit tests for the service record files (services/service_file.h) and the
 * Services tool's actions (apps/services_tool.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#define _XOPEN_SOURCE 700 /* nftw */
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sx_host.h"
#include "core.h"
#include "kernel.h"
#include "service_file.h"
#include "services.h"
#include "services_tool.h"
#include "test.h"

/* ---- the text of a record ---- */

static void test_record_text(void)
{
    char why[256];
    SxServiceRecord r = {.what = "ssh server"};
    static const char TEXT[] = "name=SSH\r\nPROGRAM=SINTRANX:SSH\r\n\r\nSTART=boot\r\n"
                               "AFTER=NET, PRINT\r\n";
    CHECK(sx_service_record_text(TEXT, sizeof TEXT - 1, &r, why, sizeof why) == 0);
    CHECK(strcmp(r.name, "SSH") == 0 && strcmp(r.program, "SINTRANX:SSH") == 0);
    CHECK(r.start == SX_SERVICE_BOOT && r.after_count == 2 && strcmp(r.after[1], "PRINT") == 0);
    CHECK(strcmp(r.what, "ssh server") == 0); /* not in the file: left */
    char out[512];
    const int n = sx_service_record_format(&r, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "NAME=SSH\r\nPROGRAM=SINTRANX:SSH\r\nSTART=BOOT\r\n"
                               "AFTER=NET,PRINT\r\n") == 0);
    SxServiceRecord back = {.what = "x"};
    CHECK(sx_service_record_text(out, (size_t)n, &back, why, sizeof why) == 0);
    CHECK(back.start == r.start && back.after_count == 2 && strcmp(back.after[0], "NET") == 0);
    CHECK(sx_service_record_format(&r, out, 10) == -1);
    /* START missing: MANUAL; AFTER empty: none; DISABLED. */
    static const char MIN[] = "NAME=A\nPROGRAM=SINTRANX:A\nAFTER=\n";
    CHECK(sx_service_record_text(MIN, sizeof MIN - 1, &back, why, sizeof why) == 0);
    CHECK(back.start == SX_SERVICE_MANUAL && back.after_count == 0);
    static const char DIS[] = "NAME=A\nPROGRAM=SINTRANX:A\nSTART=DISABLED\n";
    CHECK(sx_service_record_text(DIS, sizeof DIS - 1, &back, why, sizeof why) == 0);
    CHECK(back.start == SX_SERVICE_DISABLED);
    static const char *const BAD[] = {
        "NAME=A\nPROGRAM=SINTRANX:A\nSTART=SOMETIMES\n", /* a bad value */
        "PROGRAM=SINTRANX:A\n",                          /* no NAME */
        "NAME=A\n",                                      /* no PROGRAM */
        "NAME=A\nPROGRAM=SINTRANX:A\nCOLOUR=RED\n",      /* an unknown key */
        "NAME=A\nNAME=B\nPROGRAM=SINTRANX:A\n",          /* a key twice */
        "NAME=A\nPROGRAM=SINTRANX:A\nAFTER=B-1\n",       /* a bad AFTER name */
        "NAME=A\nPROGRAM=SINTRANX:A\nAFTER=A\n",         /* itself */
        "NAME=TOOLONGNAME\nPROGRAM=SINTRANX:A\n",        /* 11 characters */
        "NAME=A\nPROGRAM=SINTRANX:A\nNO EQUALS\n",
        "NAME=A\x01\nPROGRAM=SINTRANX:A\n",
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        SxServiceRecord keep = {.name = "KEEP"};
        why[0] = '\0';
        CHECK(sx_service_record_text(BAD[i], strlen(BAD[i]), &keep, why, sizeof why) == -1);
        CHECK(strcmp(keep.name, "KEEP") == 0 && why[0] != '\0');
    }
    CHECK(sx_service_record_text(BAD[3], strlen(BAD[3]), &back, why, sizeof why) == -1 &&
          strstr(why, "COLOUR") != NULL);
}

/* ---- the record files, on a SINTRAN root of their own ---- */

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
} World;

static void put(const World *w, const char *name, const char *text)
{
    char path[128];
    (void)snprintf(path, sizeof path, "%s/%s", w->dir, name);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL && fputs(text, f) >= 0 && fclose(f) == 0);
}

/* A host file's bytes into out; "" when there is none. */
static void get(const World *w, const char *name, char *out, size_t n)
{
    char path[128];
    (void)snprintf(path, sizeof path, "%s/%s", w->dir, name);
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f != NULL)
    {
        const size_t got = fread(out, 1, n - 1, f);
        out[got] = '\0';
        (void)fclose(f);
    }
}

static void world_up(World *w)
{
    char path[64];
    char why[512] = "";
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxsvcXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    put(w, "USERS.JSON",
        "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
        "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":1}]}\n");
    static const char *const USERS[] = {"SYSTEM", "GUEST"};
    for (int i = 0; i < 2; i++)
    {
        (void)snprintf(path, sizeof path, "%s/%s", w->dir, USERS[i]);
        CHECK(sx_mkdir(path, 0700) == 0);
    }
    w->k = sx_kernel_start();
    CHECK(sx_core_start(w->k, w->dir) == 0);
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

/* Is there a file at name under the world's root? */
static int there(const World *w, const char *name)
{
    char path[512];
    struct stat st;
    (void)snprintf(path, sizeof path, "%s/%s", w->dir, name);
    return stat(path, &st) == 0;
}

/* The records live in SINTRANX/services/ beside USERS.JSON, never in a user's folder: save
 * writes NAME.SRVC there and nothing in SYSTEM's folder; load reads it back; refusals by name. */
static void test_record_files(void)
{
    World w;
    world_up(&w);
    SxServiceFiles *f = sx_service_files_open(w.r);
    CHECK(f != NULL);
    char why[512] = "";
    SxServiceRecord r = {.name = "SSH", .what = "ssh server", .start = SX_SERVICE_BOOT,
                         .program = "SINTRANX:SSH"};
    SxServiceRecord got = {.what = "ssh server"};
    CHECK(sx_service_files_load(f, "SSH", &got, why, sizeof why) == 0); /* none yet */
    CHECK(sx_service_files_save(f, &r, why, sizeof why) == 0);
    char text[512];
    get(&w, "SINTRANX/services/SSH.json", text, sizeof text);
    CHECK(strstr(text, "\"name\": \"SSH\"") != NULL);
    CHECK(strstr(text, "\"program\": \"SINTRANX:SSH\"") != NULL);
    CHECK(strstr(text, "\"start\": \"boot\"") != NULL);
    CHECK(!there(&w, "SINTRANX/services/SSH.SRVC"));
    CHECK(!there(&w, "SYSTEM/SSH.SRVC"));
    CHECK(!there(&w, "SYSTEM/SSH.SRVC.xat"));
    CHECK(sx_service_files_load(f, "SSH", &got, why, sizeof why) == 1);
    CHECK(got.start == SX_SERVICE_BOOT && strcmp(got.program, "SINTRANX:SSH") == 0);
    /* Parameters and a comment are kept. */
    char pwhy[128];
    CHECK(sx_service_param_set(&r, "port", "2222", pwhy, sizeof pwhy) == 0);
    CHECK(sx_service_param_set(&r, "address", "0.0.0.0", pwhy, sizeof pwhy) == 0);
    (void)snprintf(r.comment, sizeof r.comment, "open to the lab \"net\"");
    CHECK(sx_service_files_save(f, &r, why, sizeof why) == 0);
    get(&w, "SINTRANX/services/SSH.json", text, sizeof text);
    CHECK(strstr(text, "\"port\": \"2222\"") != NULL);
    SxServiceRecord p = {.what = "ssh server"};
    CHECK(sx_service_files_load(f, "SSH", &p, why, sizeof why) == 1);
    CHECK(p.param_count == 2 && strcmp(sx_service_param(&p, "address"), "0.0.0.0") == 0);
    CHECK(strcmp(p.comment, "open to the lab \"net\"") == 0);
    /* Saved again over the old one: the new text. */
    r.start = SX_SERVICE_DISABLED;
    (void)snprintf(r.after[0], sizeof r.after[0], "NET");
    r.after_count = 1;
    CHECK(sx_service_files_save(f, &r, why, sizeof why) == 0);
    CHECK(sx_service_files_load(f, "SSH", &got, why, sizeof why) == 1);
    CHECK(got.start == SX_SERVICE_DISABLED && got.after_count == 1);
    /* Its NAME is another than the file's. */
    put(&w, "SINTRANX/services/NET.json", "{\"name\": \"SSH\", \"program\": \"SINTRANX:SSH\"}");
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == -1);
    CHECK(strstr(why, "NET") != NULL);
    /* Not JSON, an unknown key, a bad start: refused by name. */
    put(&w, "SINTRANX/services/NET.json", "NAME=NET");
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == -1);
    put(&w, "SINTRANX/services/NET.json",
        "{\"name\": \"NET\", \"program\": \"SINTRANX:NET\", \"colour\": \"red\"}");
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == -1);
    CHECK(strstr(why, "colour") != NULL);
    put(&w, "SINTRANX/services/NET.json",
        "{\"name\": \"NET\", \"program\": \"SINTRANX:NET\", \"start\": \"sometimes\"}");
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == -1);
    /* The store adapter writes the same way. */
    SxServiceRecord n = {.name = "NET", .what = "net", .program = "SINTRANX:NET"};
    CHECK(sx_service_files_store(f, &n, why, sizeof why) == 0);
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == 1);
    sx_service_files_close(f);
    world_down(&w);
}

/* A record an older sintranx left in SYSTEM's folder ((SYSTEM)SSH:SRVC) is moved once, at
 * open: its text into SINTRANX/services/, the SINTRAN file deleted (side file too). A record
 * already in the new place is kept; the old one is still deleted. */
static void test_record_move(void)
{
    World w;
    world_up(&w);
    put(&w, "SYSTEM/SSH.SRVC", "NAME=SSH\r\nPROGRAM=SINTRANX:SSH\r\nSTART=BOOT\r\nAFTER=\r\n");
    put(&w, "SYSTEM/SSH.SRVC.xat", "{\"rights\": 31}\n");
    SxServiceFiles *f = sx_service_files_open(w.r);
    CHECK(f != NULL);
    CHECK(!there(&w, "SYSTEM/SSH.SRVC"));
    CHECK(!there(&w, "SYSTEM/SSH.SRVC.xat"));
    char text[512];
    get(&w, "SINTRANX/services/SSH.json", text, sizeof text);
    CHECK(strstr(text, "\"start\": \"boot\"") != NULL);
    CHECK(!there(&w, "SINTRANX/services/SSH.SRVC"));
    char why[512] = "";
    SxServiceRecord got = {.what = "ssh server"};
    CHECK(sx_service_files_load(f, "SSH", &got, why, sizeof why) == 1);
    CHECK(got.start == SX_SERVICE_BOOT);
    sx_service_files_close(f);
    /* Both there: the new one wins, the old one goes. */
    put(&w, "SYSTEM/SSH.SRVC", "NAME=SSH\r\nPROGRAM=SINTRANX:SSH\r\nSTART=DISABLED\r\n");
    put(&w, "SYSTEM/SSH.SRVC.xat", "{\"rights\": 31}\n");
    f = sx_service_files_open(w.r);
    CHECK(f != NULL);
    CHECK(!there(&w, "SYSTEM/SSH.SRVC"));
    get(&w, "SINTRANX/services/SSH.json", text, sizeof text);
    CHECK(strstr(text, "\"start\": \"boot\"") != NULL);
    sx_service_files_close(f);
    /* An old KEY=VALUE file in the services folder (sintranx f21f53f wrote them there) is read
     * once and written again as JSON; the old file goes. A bad one is left as it is. */
    put(&w, "SINTRANX/services/NET.SRVC", "NAME=NET\r\nPROGRAM=SINTRANX:NET\r\nSTART=MANUAL\r\n");
    put(&w, "SINTRANX/services/BAD.SRVC", "NAME=BAD\r\nCOLOUR=RED\r\n");
    f = sx_service_files_open(w.r);
    CHECK(f != NULL);
    CHECK(!there(&w, "SINTRANX/services/NET.SRVC"));
    CHECK(there(&w, "SINTRANX/services/NET.json"));
    CHECK(there(&w, "SINTRANX/services/BAD.SRVC") && !there(&w, "SINTRANX/services/BAD.json"));
    CHECK(sx_service_files_load(f, "NET", &got, why, sizeof why) == 1);
    CHECK(got.start == SX_SERVICE_MANUAL && strcmp(got.program, "SINTRANX:NET") == 0);
    /* A file in SYSTEM's folder made later is not a record: not read. */
    put(&w, "SYSTEM/LATE.SRVC", "NAME=LATE\nPROGRAM=SINTRANX:LATE\n");
    CHECK(sx_service_files_load(f, "LATE", &got, why, sizeof why) == 0);
    sx_service_files_close(f);
    world_down(&w);
}

/* ---- the Services tool's actions ---- */

typedef struct
{
    int starts;
    int stops;
    size_t users;
} Svc;

static int svc_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    Svc *v = ctx;
    (void)why;
    (void)whyn;
    v->starts++;
    (void)snprintf(where, wheren, "here");
    return 0;
}

static void svc_stop(void *ctx, const char *text)
{
    Svc *v = ctx;
    (void)text;
    v->stops++;
}

static size_t svc_users(void *ctx, char *names, size_t size)
{
    const Svc *v = ctx;
    (void)snprintf(names, size, "%s", (v->users > 0) ? "GUEST over ssh" : "");
    return v->users;
}

static int save_ok(void *ctx, const SxServiceRecord *r, char *why, size_t whyn)
{
    (void)ctx;
    (void)r;
    (void)why;
    (void)whyn;
    return 0;
}

static void add_svc(SxServices *s, Svc *v, const char *name, const char *after)
{
    char why[128];
    SxServiceRecord r = {.start = SX_SERVICE_MANUAL};
    (void)snprintf(r.name, sizeof r.name, "%s", name);
    (void)snprintf(r.what, sizeof r.what, "%s server", name);
    if (after != NULL)
    {
        (void)snprintf(r.after[0], sizeof r.after[0], "%s", after);
        r.after_count = 1;
    }
    const SxServiceOps ops = {svc_start, svc_stop, svc_users, v};
    CHECK(sx_services_add(s, &r, &ops, why, sizeof why) == 0);
}

/* The Services tool changes the whole system: its row is marked system, so its own window
 * wears the system band (sx_native_is_system), not only its question boxes. */
static void test_tool_system_band(void)
{
    CHECK(sx_services_tool_program()->system);
}

static int svc_fail(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    (void)ctx;
    (void)where;
    (void)wheren;
    (void)snprintf(why, whyn, "another program already uses port 22 on 127.0.0.1");
    return -1;
}

/* Settings in the tool: "name=value" pairs set (an empty value takes one away), a comment, the
 * text the window shows; a service whose start failed shows "failed" and the reason. */
static void test_tool_settings(void)
{
    SxServices *s = sx_services_create(NULL);
    char why[512];
    SxServiceRecord r = {
        .name = "SSH", .what = "ssh server", .start = SX_SERVICE_MANUAL, .program = "SINTRANX:SSH"};
    const SxServiceOps ops = {svc_fail, svc_stop, NULL, NULL};
    CHECK(sx_services_add(s, &r, &ops, why, sizeof why) == 0);
    const SxServiceStore store = {save_ok, NULL};
    sx_services_set_store(s, &store);
    const SxSvcHost h = {.services = s, .stop = NULL, .ctx = NULL};
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_SETTINGS, "SSH", "port=2222 address=0.0.0.0", false,
                     why, sizeof why) == 0);
    CHECK(sx_services_record(s, "SSH", &r) == 0 && r.param_count == 2);
    char text[256];
    sx_svc_settings_text(&r, text, sizeof text);
    CHECK(strcmp(text, "port=2222 address=0.0.0.0") == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_SETTINGS, "SSH", "address=", false, why,
                     sizeof why) == 0);
    CHECK(sx_services_record(s, "SSH", &r) == 0 && r.param_count == 1);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_SETTINGS, "SSH", "port", false, why, sizeof why) == -1);
    CHECK(strstr(why, "name=value") != NULL);
    CHECK(sx_svc_act(&h, "GUEST", SX_SVC_SETTINGS, "SSH", "port=1", false, why, sizeof why) == -1);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_COMMENT, "SSH", "lab only", false, why, sizeof why) ==
          0);
    CHECK(sx_services_record(s, "SSH", &r) == 0 && strcmp(r.comment, "lab only") == 0);
    /* The start fails: the row says failed, the detail FAILED and why, in plain words. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_START, "SSH", "", false, why, sizeof why) == -1);
    char rows[2][SX_SVC_ROW_MAX];
    CHECK(sx_svc_rows(s, rows, 2) == 1 && strstr(rows[0], "failed") != NULL);
    sx_svc_detail(s, "SSH", text, sizeof text);
    CHECK(strstr(text, "FAILED: another program already uses port 22") != NULL);
    CHECK(strstr(text, "port=2222") != NULL && strstr(text, "lab only") != NULL);
    /* What it runs, and whether that is built into sintranx (PLAN J4). */
    CHECK(strstr(text, "Program: SINTRANX:SSH (built into sintranx). Settings:") != NULL);
    sx_services_destroy(s);
}

static void test_tool_actions(void)
{
    SxServices *s = sx_services_create(NULL);
    Svc a = {0};
    Svc b = {.users = 1};
    add_svc(s, &a, "SSH", NULL);
    add_svc(s, &b, "PRINT", "SSH");
    const SxServiceStore store = {save_ok, NULL};
    sx_services_set_store(s, &store);
    const SxSvcHost h = {.services = s, .stop = NULL, .ctx = NULL};
    char why[512];
    /* The rows: name, state, start mode, depends on. */
    char rows[4][SX_SVC_ROW_MAX];
    CHECK(sx_svc_rows(s, rows, 4) == 2);
    CHECK(strstr(rows[0], "SSH") != NULL && strstr(rows[0], "stopped") != NULL &&
          strstr(rows[0], "Manual") != NULL);
    CHECK(strstr(rows[1], "PRINT") != NULL && strstr(rows[1], "SSH") != NULL);
    /* Only SYSTEM. */
    CHECK(sx_svc_act(&h, "GUEST", SX_SVC_START, "SSH", "", false, why, sizeof why) == -1);
    /* Start PRINT: SSH first. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_START, "PRINT", "", false, why, sizeof why) == 0);
    CHECK(a.starts == 1 && b.starts == 1);
    CHECK(sx_svc_rows(s, rows, 4) == 2 && strstr(rows[0], "running") != NULL);
    /* Stop SSH: asks first, naming the dependant and PRINT's user; Cancel leaves it. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_STOP, "SSH", "", false, why, sizeof why) ==
          SX_SVC_ASK);
    CHECK(strstr(why, "PRINT") != NULL);
    CHECK(a.stops == 0 && b.stops == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_STOP, "SSH", "", true, why, sizeof why) == 0);
    CHECK(a.stops == 1 && b.stops == 1);
    /* Restart of a running one: stopped, then started; of PRINT with a user, asked first. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_START, "SSH", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_RESTART, "SSH", "", false, why, sizeof why) == 0);
    CHECK(a.stops == 2 && a.starts == 3);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_START, "PRINT", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_RESTART, "PRINT", "", false, why, sizeof why) ==
          SX_SVC_ASK);
    CHECK(strstr(why, "GUEST over ssh") != NULL);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_RESTART, "PRINT", "", true, why, sizeof why) == 0);
    CHECK(b.stops == 2 && b.starts == 3);
    /* Start modes and depends on, saved through the store. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_AUTOMATIC, "SSH", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_rows(s, rows, 4) == 2 && strstr(rows[0], "Automatic") != NULL);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_DISABLED, "PRINT", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_rows(s, rows, 4) == 2 && strstr(rows[1], "Disabled") != NULL);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_MANUAL, "PRINT", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_DEPENDS, "SSH", "PRINT", false, why, sizeof why) ==
          -1);
    CHECK(strstr(why, "ring") != NULL);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_DEPENDS, "PRINT", "", false, why, sizeof why) == 0);
    CHECK(sx_svc_rows(s, rows, 4) == 2 && strstr(rows[1], "SSH") == NULL);
    /* Stop all for the end. */
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_STOP, "PRINT", "", true, why, sizeof why) == 0);
    CHECK(sx_svc_act(&h, "SYSTEM", SX_SVC_STOP, "SSH", "", true, why, sizeof why) == 0);
    sx_services_destroy(s);
}

const TestCase svcadmin_tests[] = {
    {"record_text", test_record_text},
    {"record_files", test_record_files},
    {"record_move", test_record_move},
    {"tool_settings", test_tool_settings},
    {"tool_actions", test_tool_actions},
    {"tool_system_band", test_tool_system_band},
    {NULL, NULL},
};
