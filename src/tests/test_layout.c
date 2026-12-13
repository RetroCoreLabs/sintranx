/*
 * test_layout.c - every built-in tool window shows its own texts whole at its default size:
 * no button, label or list row is narrower than its text, and nothing runs past the window's
 * edge (sx_win_cut_texts). The tools run as on the desktop, on a test root.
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

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "core.h"
#include "kernel.h"
#include "inspector.h"
#include "keys_tool.h"
#include "native_programs.h"
#include "network_tool.h"
#include "program.h"
#include "run.h"
#include "services.h"
#include "services_tool.h"
#include "tasks.h"
#include "test.h"
#include "time_tool.h"
#include "users_tool.h"
#include "ui.h"
#include "wincall.h"
#include "wincalls.h"

/* The proc table of sintranx (proc/). */
#include "proc.h"

#define WAIT_UNTIL(cond)                                                                       \
    do                                                                                         \
    {                                                                                          \
        const Uint64 end_ = SDL_GetTicks() + 5000;                                             \
        while (!(cond) && SDL_GetTicks() < end_)                                               \
        {                                                                                      \
            SDL_Delay(5);                                                                      \
        }                                                                                      \
    } while (0)

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxWinService *w;
    SxTasks *tasks;
    SxProcTable *procs;
    SxServices *services;
    SxSvcHost svc_host;
    SxKeysHost keys_host;
    SxNetworkHost net_host;
} Desk;

static int svc_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    (void)ctx;
    (void)why;
    (void)whyn;
    (void)snprintf(where, wheren, "here");
    return 0;
}

static void svc_stop(void *ctx, const char *text)
{
    (void)ctx;
    (void)text;
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static void desk_up(Desk *d)
{
    memset(d, 0, sizeof *d);
    (void)snprintf(d->dir, sizeof d->dir, "/tmp/sxlayXXXXXX");
    CHECK(mkdtemp(d->dir) != NULL);
    char path[64];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", d->dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0,"
                    "\"ndfs.pages_reserved\":100,\"ndfs.pages_used\":3},"
                    "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9}]}\n",
                    f);
        CHECK(fclose(f) == 0);
    }
    static const char *const USERS[] = {"SYSTEM", "GUEST"};
    for (int i = 0; i < 2; i++)
    {
        (void)snprintf(path, sizeof path, "%s/%s", d->dir, USERS[i]);
        CHECK(sx_mkdir(path, 0700) == 0);
    }
    d->k = sx_kernel_start();
    CHECK(sx_core_start(d->k, d->dir) == 0);
    char why[512] = "";
    d->r = sx_runner_create(d->k, d->dir, why, sizeof why);
    CHECK(d->r != NULL);
    d->w = sx_win_create();
    d->tasks = sx_tasks_create(NULL);
    d->procs = sx_procs_create(d->w, d->tasks, NULL);
    sx_runner_set_procs(d->r, d->procs);
    d->services = sx_services_create(NULL);
    SxServiceRecord rec = {.start = SX_SERVICE_MANUAL};
    (void)snprintf(rec.name, sizeof rec.name, "SSH");
    (void)snprintf(rec.what, sizeof rec.what, "ssh server");
    const SxServiceOps ops = {svc_start, svc_stop, NULL, NULL};
    CHECK(sx_services_add(d->services, &rec, &ops, why, sizeof why) == 0);
    d->svc_host.services = d->services;
    d->keys_host.runner = d->r;
    SxSubsystems *ss = sx_runner_subsystems(d->r);
    CHECK(sx_native_add(ss, sx_services_tool_program(), &d->svc_host) == 0);
    CHECK(sx_native_add(ss, sx_users_tool_program(), d->r) == 0);
    CHECK(sx_native_add(ss, sx_keys_tool_program(), &d->keys_host) == 0);
    CHECK(sx_native_add(ss, sx_key_list_program(), &d->keys_host) == 0);
    CHECK(sx_native_add(ss, sx_inspector_program(), d->r) == 0);
    d->net_host.runner = d->r;
    CHECK(sx_native_add(ss, sx_network_tool_program(), &d->net_host) == 0);
    CHECK(sx_native_add(ss, sx_time_tool_program(), d->r) == 0);
}

static void desk_down(Desk *d)
{
    sx_procs_destroy(d->procs);
    sx_tasks_destroy(d->tasks);
    sx_win_destroy(d->w);
    sx_runner_destroy(d->r);
    sx_services_destroy(d->services);
    CHECK(sx_core_stop(d->k) == 0);
    sx_kernel_stop(d->k);
    (void)nftw(d->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* Start a tool as SYSTEM, wait until its window has all its elements (the count stays the
 * same for a while), and check nothing in it is cut; then stop it. */
static void check_tool(Desk *d, const char *name)
{
    char why[256] = "";
    const SxProgramWhere where = {.user = "SYSTEM"};
    SxSubsystems *ss = sx_runner_subsystems(d->r);
    const uint32_t number = sx_program_start(ss, &where, name, "", why, sizeof why);
    CHECK(number != 0);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    WAIT_UNTIL(sx_win_next_new(d->w, &n));
    CHECK(n.handle != 0);
    size_t before = 0;
    size_t now = sx_win_count(d->w);
    for (int tries = 0; tries < 100 && (now != before || now < 3); tries++)
    {
        SDL_Delay(50);
        before = now;
        now = sx_win_count(d->w);
    }
    char cut[1024];
    const size_t found = sx_win_cut_texts(d->w, n.handle, cut, sizeof cut);
    if (found != 0)
    {
        printf("  %s: %zu cut: %s\n", name, found, cut);
    }
    CHECK(found == 0);
    (void)sx_program_stop(ss, number);
    WAIT_UNTIL(!sx_program_running(ss, number));
    sx_programs_reap(ss, false);
}

static void test_tools_fit(void)
{
    Desk d;
    desk_up(&d);
    check_tool(&d, "Services");
    check_tool(&d, "Users");
    check_tool(&d, "KeyboardKeys");
    check_tool(&d, "KeyList");
    check_tool(&d, "Inspector");
    check_tool(&d, "Network");
    check_tool(&d, "Time & date");
    desk_down(&d);
}

/* The y of the first element line of kind `kind` whose text is `text` in a window_read dump
 * (sx_win_read: `kind x,y,w,h ... "text"`); -1 when there is none. */
static int element_y(const char *dump, const char *kind, const char *text)
{
    char want[96];
    (void)snprintf(want, sizeof want, "\"%s\"", text);
    const size_t kn = strlen(kind);
    for (const char *line = dump; line != NULL && *line != '\0';)
    {
        const char *end = strchr(line, '\n');
        const size_t len = end != NULL ? (size_t)(end - line) : strlen(line);
        char one[256];
        const size_t m = len < sizeof one - 1 ? len : sizeof one - 1;
        memcpy(one, line, m);
        one[m] = '\0';
        int x = 0;
        int y = 0;
        if (strncmp(one, kind, kn) == 0 && one[kn] == ' ' && strstr(one, want) != NULL &&
            sscanf(one + kn + 1, "%d,%d", &x, &y) == 2)
        {
            return y;
        }
        line = end != NULL ? end + 1 : NULL;
    }
    return -1;
}

/* BUGS S69: SINTRAN's CREATE-USER takes a name only (ND-60.128.5 page 68; lane 2: the new user
 * has 0 of 0 pages, more parameters are passed over); space is given by GIVE-USER-SPACE. So the
 * pages field stands on the row of Give space and Take space, under its own label, and Create,
 * Delete and Clear password stand on the name's row. */
static void test_users_pages_row(void)
{
    Desk d;
    desk_up(&d);
    char why[256] = "";
    const SxProgramWhere where = {.user = "SYSTEM"};
    SxSubsystems *ss = sx_runner_subsystems(d.r);
    const uint32_t number = sx_program_start(ss, &where, "Users", "", why, sizeof why);
    CHECK(number != 0);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    WAIT_UNTIL(sx_win_next_new(d.w, &n));
    static char dump[16384];
    int name_y = -1;
    int pages_y = -1;
    for (int tries = 0; tries < 100 && (name_y < 0 || pages_y < 0); tries++)
    {
        SDL_Delay(50);
        (void)sx_win_read(d.w, n.handle, dump, sizeof dump);
        name_y = element_y(dump, "label", "Name:");
        pages_y = element_y(dump, "label", "Pages to give or take:");
    }
    CHECK(name_y >= 0);
    CHECK(pages_y > name_y);
    const int create_y = element_y(dump, "button", "Create");
    const int give_y = element_y(dump, "button", "Give space");
    CHECK(create_y >= 0 && create_y < pages_y - 4);
    CHECK(element_y(dump, "button", "Delete") == create_y);
    CHECK(element_y(dump, "button", "Clear password") == create_y);
    CHECK(give_y > create_y && give_y >= pages_y - 8 && give_y <= pages_y);
    CHECK(element_y(dump, "button", "Take space") == give_y);
    (void)sx_program_stop(ss, number);
    WAIT_UNTIL(!sx_program_running(ss, number));
    sx_programs_reap(ss, false);
    desk_down(&d);
}

/* The wrap rule: break at spaces, drop the spaces at a break, cut a too long word. */
static void test_wrap(void)
{
    size_t st[8];
    size_t ln[8];
    const char *s = "Choose a service first.";
    CHECK(sx_ui_wrap((const uint8_t *)s, strlen(s), 10, st, ln, 8) == 3);
    CHECK(st[0] == 0 && ln[0] == 8 && st[1] == 9 && ln[1] == 7 && st[2] == 17 && ln[2] == 6);
    CHECK(sx_ui_wrap((const uint8_t *)"ABCDEFGHIJKL", 12, 5, st, ln, 8) == 3 && ln[2] == 2);
    CHECK(sx_ui_wrap((const uint8_t *)"", 0, 5, st, ln, 8) == 0);
    CHECK(sx_ui_wrap((const uint8_t *)s, strlen(s), 80, NULL, NULL, 0) == 1);
}

/* UTF-8 from host code (RetroTermWeb's key titles, C string literals) into the 8-bit text of the
 * window call, one byte a cell, read as Latin-1 by the font (SDL's 8 x 8 font: glyphs 33-126
 * and 161-255). Before the change the bytes went in as they were: "(\xC2\xAB)" drew as "(Â«)". */
static void test_text_8bit(void)
{
    uint8_t out[64];
    /* ASCII stays. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "SEARCH") == 6 && memcmp(out, "SEARCH", 6) == 0);
    /* Latin-1 letters and signs: one byte each, the font's own glyph. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "(\xC2\xAB)") == 3 && out[1] == 0xABu);
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xC2\xB7\xC2\xB7\xC2\xB7") == 3 && out[0] == 0xB7u &&
          out[2] == 0xB7u);
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xC3\x98\xC3\xA6\xC3\x85") == 3 && out[0] == 0xD8u &&
          out[1] == 0xE6u && out[2] == 0xC5u);
    /* Not in the font, with a plain look-alike in it: single guillemets, arrows. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xE2\x80\xB9\xE2\x80\xBA") == 2 && out[0] == '<' &&
          out[1] == '>');
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xE2\x86\x90\xE2\x86\x92\xE2\x86\x91\xE2\x86\x93") ==
              4 &&
          memcmp(out, "<>^v", 4) == 0);
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xE2\x87\x90\xE2\x87\x92") == 2 &&
          memcmp(out, "<>", 2) == 0);
    /* Anything else: one '?' a character, never its bytes. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "a\xE2\x82\xAC" "b") == 3 && memcmp(out, "a?b", 3) == 0);
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xF0\x9F\x98\x80") == 1 && out[0] == '?');
    /* Bytes that are not UTF-8: one '?' each. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "x\xAB" "y") == 3 && memcmp(out, "x?y", 3) == 0);
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xC3") == 1 && out[0] == '?');
    /* Latin-1 code points the font has no glyph for (128-160): '?'. */
    CHECK(sx_ui_from_utf8(out, sizeof out, "\xC2\x85") == 1 && out[0] == '?');
    /* Cut at the room. */
    CHECK(sx_ui_from_utf8(out, 3, "\xC2\xAB\xC2\xAB\xC2\xAB\xC2\xAB") == 3);
    /* Widths count characters, not bytes. */
    CHECK(sx_ui_chars("(\xC2\xAB)") == 3);
    CHECK(sx_calls_label_w("\xC2\xAB") == sx_ui_char_w(sx_ui_default_theme()));
}

const TestCase layout_tests[] = {
    {"wrap", test_wrap},
    {"text_8bit", test_text_8bit},
    {"tools_fit", test_tools_fit},
    {"users_pages_row", test_users_pages_row},
    {NULL, NULL},
};
