/*
 * test_native.c - the native program door into the kernel (native/native.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Each test makes a SINTRAN root of its own in /tmp with the user list of the lane-2 pack
 * (SYSTEM, GUEST), runs the kernel on it and removes the whole folder at the end.
 */
#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "kernel.h"
#include "native.h"
#include "nativetext.h"
#include "run.h"
#include "test.h"

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static int write_users(const char *dir)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    FILE *f = fopen(path, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs("{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":9}]}\n",
                f);
    return fclose(f);
}

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxConsole *c;
    SxSession *s;
} World;

/* A kernel on a fresh root, and one session as user. */
static void world_up(World *w, const char *user)
{
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxnatXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    CHECK(write_users(w->dir) == 0);
    w->k = sx_kernel_start();
    CHECK(w->k != NULL);
    CHECK(sx_core_start(w->k, w->dir) == 0);
    char why[512] = "";
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
    CHECK(sx_runner_check_user(w->r, user, why, sizeof why) == 0);
    w->c = sx_console_create();
    w->s = sx_session_create(w->r, w->c, user, 0);
    CHECK(w->s != NULL);
}

static void world_down(World *w)
{
    sx_console_close(w->c);
    sx_session_destroy(w->r, w->s);
    sx_console_destroy(w->c);
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* The users come in the order of the root's user list. */
static void test_users(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    char names[4][SX_NATIVE_USER_MAX];
    size_t count = 0;
    char why[256];
    CHECK(sx_native_users(n, names, 4, &count, why, sizeof why) == 0);
    CHECK(count == 2);
    CHECK(strcmp(names[0], "SYSTEM") == 0 && strcmp(names[1], "GUEST") == 0);
    /* Room for one: the count still says two, one name written. */
    CHECK(sx_native_users(n, names, 1, &count, why, sizeof why) == 0 && count == 2);
    sx_native_close(n);
    world_down(&w);
}

/* A file the user made (CREATE-FILE through ndmonlib) is in their listing, with the user as
 * its owner and all letters of the own tier its caller's. */
static void test_own_file(void)
{
    World w;
    world_up(&w, "GUEST");
    char why[256];
    const int made = sx_session_command(w.r, w.s, "CREATE-FILE", "SXNAT:DATA,0", why, sizeof why);
    CHECK(made == 0);
    if (made != 0)
    {
        printf("CREATE-FILE gave %d: %s\n", made, why);
    }
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    SxNativeFile files[8];
    size_t count = 0;
    CHECK(sx_native_files(n, "guest", files, 8, &count, why, sizeof why) == 0);
    bool found = false;
    for (size_t i = 0; i < count; i++)
    {
        found = found || (strcmp(files[i].name_type, "SXNAT:DATA") == 0);
    }
    CHECK(found);
    SxNativeRights rights;
    CHECK(sx_native_file_rights(n, "GUEST", "SXNAT:DATA", &rights, why, sizeof why) == 0);
    CHECK(SDL_strcasecmp(rights.owner, "GUEST") == 0);
    if (SDL_strcasecmp(rights.owner, "GUEST") != 0)
    {
        printf("owner '%s' word %o tier %o why '%s'\n", rights.owner, rights.word, rights.tier,
               why);
    }
    sx_native_close(n);
    world_down(&w);
}

/* Bad arguments and bad names are refused by name, never answered with made-up data. */
static void test_refusals(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    CHECK(n != NULL);
    CHECK(sx_native_open(NULL, w.s) == NULL);
    char why[256];
    SxNativeFile files[2];
    size_t count = 7;
    CHECK(sx_native_files(n, "", files, 2, &count, why, sizeof why) != 0);
    CHECK(strstr(why, "empty or too long") != NULL);
    CHECK(sx_native_files(NULL, "GUEST", files, 2, &count, why, sizeof why) != 0);
    SxNativeRights rights;
    CHECK(sx_native_file_rights(n, "GUEST", "NOCOLON", &rights, why, sizeof why) != 0);
    CHECK(strstr(why, "NAME:TYPE") != NULL);
    sx_native_close(n);
    world_down(&w);
}


/* ---- text files (native/nativetext.h) ---- */

/* The host file of a SINTRAN file, written by the test as the pack's copy program would. */
static void put_host(const World *w, const char *name, const char *bytes, size_t n, bool flag)
{
    char path[200];
    (void)snprintf(path, sizeof path, "%s/GUEST", w->dir);
    (void)sx_mkdir(path, 0777);
    (void)snprintf(path, sizeof path, "%s/GUEST/%s", w->dir, name);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL && fwrite(bytes, 1, n, f) == n && fclose(f) == 0);
    if (flag)
    {
        (void)snprintf(path, sizeof path, "%s/GUEST/%s.xat", w->dir, name);
        f = fopen(path, "w");
        CHECK(f != NULL && fputs("{\"ndfs.parity\": true}\n", f) >= 0 && fclose(f) == 0);
    }
}

static bool host_is(const World *w, const char *name, const char *bytes, size_t n)
{
    char path[200];
    char got[256];
    (void)snprintf(path, sizeof path, "%s/GUEST/%s", w->dir, name);
    FILE *f = fopen(path, "rb");
    const size_t have = (f != NULL) ? fread(got, 1, sizeof got, f) : 0;
    if (f != NULL)
    {
        (void)fclose(f);
    }
    return f != NULL && have == n && memcmp(got, bytes, n) == 0;
}

static bool flagged(const World *w, const char *name)
{
    char path[200];
    char got[1024] = "";
    (void)snprintf(path, sizeof path, "%s/GUEST/%s.xat", w->dir, name);
    FILE *f = fopen(path, "rb");
    if (f != NULL)
    {
        got[fread(got, 1, sizeof got - 1, f)] = '\0';
        (void)fclose(f);
    }
    return strstr(got, "ndfs.parity\"") != NULL && strstr(got, "true") != NULL;
}

/* Open name, check its text, save it unchanged, save `then`, close. */
static void edit(SxNative *n, const char *spec, const char *text, const char *then)
{
    SxNativeText f;
    uint8_t *got = NULL;
    size_t len = 0;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_open(n, spec, 1000, &f, &got, &len, why) == 0);
    if (got == NULL)
    {
        printf("%s: %s\n", spec, why);
        return;
    }
    CHECK(len == strlen(text) && memcmp(got, text, len) == 0);
    CHECK(sx_native_text_save(n, &f, got, len, why) == 0);
    if (then != NULL)
    {
        CHECK(sx_native_text_save(n, &f, (const uint8_t *)then, strlen(then), why) == 0);
    }
    if (why[0] != '\0')
    {
        printf("%s: %s\n", spec, why);
    }
    SDL_free(got);
    sx_native_text_close(n, &f);
}

/* Each kind of file comes back byte for byte, keeps its kind, and gets longer and shorter. */
static void test_text_round_trip(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    put_host(&w, "FLAG.SYMB", "CAB\r\nC\r\n", 8, true);
    edit(n, "(GUEST)FLAG:SYMB", "CAB\nC\n", NULL);
    CHECK(host_is(&w, "FLAG.SYMB", "CAB\r\nC\r\n", 8) && flagged(&w, "FLAG.SYMB"));
    edit(n, "FLAG", "CAB\nC\n", "C"); /* shorter; the session's user, type SYMB */
    CHECK(host_is(&w, "FLAG.SYMB", "C", 1) && flagged(&w, "FLAG.SYMB"));
    edit(n, "FLAG:SYMB", "C", "");
    CHECK(host_is(&w, "FLAG.SYMB", "", 0));
    edit(n, "FLAG:SYMB", "", "AC\n");
    CHECK(host_is(&w, "FLAG.SYMB", "AC\r\n", 4) && flagged(&w, "FLAG.SYMB"));
    /* Raw with parity: C 303 octal, CR 215 octal; A and LF have an even number of ones. */
    put_host(&w, "RAW.TEXT", "\xC3" "A\x8D\x0A", 4, false);
    edit(n, "RAW:TEXT", "CA\n", NULL);
    CHECK(host_is(&w, "RAW.TEXT", "\xC3" "A\x8D\x0A", 4) && !flagged(&w, "RAW.TEXT"));
    edit(n, "RAW:TEXT", "CA\n", "AC\nC\n");
    CHECK(host_is(&w, "RAW.TEXT", "A\xC3\x8D\x0A\xC3\x8D\x0A", 7) && !flagged(&w, "RAW.TEXT"));
    /* Raw without parity, LF and CR ends, no end at the last line. */
    put_host(&w, "PC.TEXT", "CA\nCC", 5, false);
    edit(n, "PC:TEXT", "CA\nCC", "C\n");
    CHECK(host_is(&w, "PC.TEXT", "C\n", 2) && !flagged(&w, "PC.TEXT"));
    put_host(&w, "CR.TEXT", "CA\rC\r", 5, false);
    edit(n, "CR:TEXT", "CA\nC\n", "C\n\n");
    CHECK(host_is(&w, "CR.TEXT", "C\r\r", 3));
    /* Both fit: kept, and not changed into text that would tell. */
    put_host(&w, "BOTH.TEXT", "AA\n", 3, false);
    edit(n, "BOTH:TEXT", "AA\n", "A\n");
    CHECK(host_is(&w, "BOTH.TEXT", "A\n", 2));
    SxNativeText f;
    uint8_t *got = NULL;
    size_t len = 0;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_open(n, "BOTH:TEXT", 10, &f, &got, &len, why) == 0);
    CHECK(sx_native_text_save(n, &f, (const uint8_t *)"C\n", 2, why) != 0);
    CHECK(strstr(why, "parity") != NULL && host_is(&w, "BOTH.TEXT", "A\n", 2));
    SDL_free(got);
    sx_native_text_close(n, &f);
    sx_native_close(n);
    world_down(&w);
}

static void refused(SxNative *n, const char *spec, const char *words)
{
    SxNativeText f;
    uint8_t *got = NULL;
    size_t len = 0;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_open(n, spec, 10, &f, &got, &len, why) != 0 && f.number == 0);
    CHECK(strstr(why, words) != NULL);
    if (strstr(why, words) == NULL)
    {
        printf("%s: '%s'\n", spec, why);
    }
}

/* What cannot be given back byte for byte, and what SINTRAN refuses, is refused at open. */
static void test_text_refusals(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    put_host(&w, "BIN.TEXT", "\x80" "C", 2, false);
    put_host(&w, "MIX.TEXT", "C\r\nC\n", 5, false);
    put_host(&w, "CTL.TEXT", "C\x0C", 2, false);
    put_host(&w, "LONG.TEXT", "AAAAAAAAAAA", 11, false);
    put_host(&w, "HUGE.TEXT", "AAAAAAAAAAAAAAAAAAAAA", 21, false);
    refused(n, "BIN:TEXT", "not a text file");
    refused(n, "MIX:TEXT", "more than one kind");
    refused(n, "CTL:TEXT", "control character 14B");
    refused(n, "LONG:TEXT", "the text is 11 bytes");
    refused(n, "HUGE:TEXT", "the file is 21 bytes");
    refused(n, "NONE:TEXT", "NO SUCH FILE NAME");
    refused(n, "TERMINAL", "NO SUCH FILE NAME"); /* a file name, not the device */
    refused(n, "(SCRATCH)S:DATA", "scratch");
    refused(n, "A/B:TEXT", "");
    /* 377B cannot be written: refused, its place named, the file as it was. */
    put_host(&w, "T.TEXT", "A\r\n", 3, true);
    SxNativeText f;
    uint8_t *got = NULL;
    size_t len = 0;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_open(n, "T:TEXT", 10, &f, &got, &len, why) == 0);
    CHECK(sx_native_text_save(n, &f, (const uint8_t *)"A\nB\xFF", 4, why) != 0);
    CHECK(strstr(why, "line 2, column 2") != NULL && host_is(&w, "T.TEXT", "A\r\n", 3));
    /* A second editor in the session is refused; the first goes on. */
    refused(n, "T:TEXT", "FILE ALREADY OPEN");
    /* Changed behind its back: not overwritten. */
    put_host(&w, "T.TEXT", "AA", 2, false);
    CHECK(sx_native_text_save(n, &f, got, len, why) != 0 && strstr(why, "changed") != NULL);
    CHECK(host_is(&w, "T.TEXT", "AA", 2));
    SDL_free(got);
    sx_native_text_close(n, &f);
    sx_native_close(n);
    world_down(&w);
}

/* A new file: flagged text, refused when it is there and in another user's directory. */
static void test_text_create(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    put_host(&w, "OLD.SYMB", "A", 1, true);
    SxNativeText f;
    bool exists = false;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_create(n, "NEW", (const uint8_t *)"C\n", 2, &f, &exists, why) == 0);
    CHECK(strcmp(f.spec, "(GUEST)NEW:SYMB") == 0 && host_is(&w, "NEW.SYMB", "C\r\n", 3));
    CHECK(flagged(&w, "NEW.SYMB"));
    CHECK(sx_native_text_save(n, &f, (const uint8_t *)"CC\n", 3, why) == 0);
    CHECK(host_is(&w, "NEW.SYMB", "CC\r\n", 4));
    sx_native_text_close(n, &f);
    CHECK(sx_native_text_create(n, "OLD", (const uint8_t *)"C", 1, &f, &exists, why) != 0);
    CHECK(exists && strstr(why, "FILE ALREADY EXISTS") != NULL);
    CHECK(sx_native_text_create(n, "(SYSTEM)X:SYMB", NULL, 0, &f, &exists, why) != 0);
    CHECK(!exists && strstr(why, "not measured") != NULL);
    sx_native_close(n);
    world_down(&w);
}

/* Between sessions: what one has open for editing the other is refused, with SINTRAN's text, also
 * for the same user; after the close it is given. A save goes through meanwhile. */
static void test_text_other_session(void)
{
    World w;
    world_up(&w, "GUEST");
    SxNative *n = sx_native_open(w.r, w.s);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create_plain(w.r, c, "GUEST", 0);
    SxNative *other = sx_native_open(w.r, s);
    CHECK(other != NULL);
    put_host(&w, "T.TEXT", "A\r\n", 3, true);
    SxNativeText f;
    uint8_t *got = NULL;
    size_t len = 0;
    char why[SX_NATIVE_WHY_MAX] = "";
    CHECK(sx_native_text_open(n, "T:TEXT", 10, &f, &got, &len, why) == 0);
    refused(other, "T:TEXT", "FILE ALREADY OPENED BY ANOTHER USER");
    CHECK(sx_native_text_save(n, &f, (const uint8_t *)"CA\n", 3, why) == 0);
    refused(other, "T:TEXT", "FILE ALREADY OPENED BY ANOTHER USER");
    sx_native_text_close(n, &f);
    edit(other, "T:TEXT", "CA\n", "AC\n");
    /* A session that ends gives its file back. */
    SDL_free(got);
    got = NULL;
    CHECK(sx_native_text_open(other, "T:TEXT", 10, &f, &got, &len, why) == 0);
    refused(n, "T:TEXT", "FILE ALREADY OPENED BY ANOTHER USER");
    sx_native_close(other);
    sx_session_destroy(w.r, s);
    sx_console_destroy(c);
    SDL_free(f.bytes);
    SDL_free(got);
    edit(n, "T:TEXT", "AC\n", NULL);
    sx_native_close(n);
    world_down(&w);
}

/* A file whose access word gives the caller nothing to write with: SINTRAN's own text. */
static void test_text_rights(void)
{
    World w;
    world_up(&w, "GUEST");
    char why[SX_NATIVE_WHY_MAX] = "";
    put_host(&w, "RO.TEXT", "A\r\n", 3, true);
    /* the access word as the side file keeps it: own R only (bits 0 to 4) */
    char path[200];
    (void)snprintf(path, sizeof path, "%s/GUEST/RO.TEXT.xat", w.dir);
    FILE *x = fopen(path, "w");
    CHECK(x != NULL && fputs("{\"ndfs.parity\": true, \"rights\": 1}\n", x) >= 0 && fclose(x) == 0);
    SxNative *n = sx_native_open(w.r, w.s);
    SxNativeRights rights;
    CHECK(sx_native_file_rights(n, "GUEST", "RO:TEXT", &rights, why, sizeof why) == 0);
    CHECK(rights.tier == 1);
    if (rights.tier != 1)
    {
        printf("tier %o why '%s'\n", rights.tier, why);
    }
    refused(n, "RO:TEXT", "ACCESS");
    CHECK(host_is(&w, "RO.TEXT", "A\r\n", 3));
    sx_native_close(n);
    world_down(&w);
}

const TestCase native_tests[] = {
    {"native_users", test_users},
    {"native_own_file", test_own_file},
    {"native_refusals", test_refusals},
    {"text_round_trip", test_text_round_trip},
    {"text_refusals", test_text_refusals},
    {"text_other_session", test_text_other_session},
    {"text_create", test_text_create},
    {"text_rights", test_text_rights},
    {NULL, NULL},
};
