/*
 * test_ssh.c - unit tests for the ssh server (net/): the limits and delays, an xterm's keys, the
 * options, the host key, and the server with the OpenSSH client (tests/test_ssh_client.py).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "console.h"
#include "core.h"
#include "kernel.h"
#include "line.h"
#include "proc.h"
#include "run.h"
#include "session.h"
#include "ssh.h"
#include "ssh_guard.h"
#include "ssh_key.h"
#include "ssh_setting.h"
#include "sx_files.h"
#include "test.h"
#include "xterm_keys.h"

/* ---- limits and delays ---- */

static void test_guard_limits(void)
{
    SxSshGuard *g = sx_ssh_guard_create();
    CHECK(g != NULL);
    for (int i = 0; i < SX_SSH_MAX_WAITING_ONE; i++)
    {
        CHECK(sx_ssh_guard_connect(g, "10.0.0.1") == 0);
    }
    CHECK(sx_ssh_guard_connect(g, "10.0.0.1") == -1); /* too many from one address */
    for (int i = SX_SSH_MAX_WAITING_ONE; i < SX_SSH_MAX_WAITING; i++)
    {
        CHECK(sx_ssh_guard_connect(g, "10.0.0.2") == 0);
    }
    CHECK(sx_ssh_guard_connect(g, "10.0.0.3") == -1); /* too many of all */
    sx_ssh_guard_logged_in(g, "10.0.0.1", "LANE1");   /* waits no longer */
    CHECK(sx_ssh_guard_connect(g, "10.0.0.3") == 0);
    sx_ssh_guard_leave(g, "10.0.0.3", 1);
    CHECK(sx_ssh_guard_connect(g, "10.0.0.3") == 0);
    /* Logged-in connections count for the whole. */
    int in = 1;
    sx_ssh_guard_logged_in(g, "10.0.0.3", "LANE1");
    in++;
    while (sx_ssh_guard_connect(g, "10.0.0.4") == 0 && in < 100)
    {
        sx_ssh_guard_logged_in(g, "10.0.0.4", "LANE1");
        in++;
    }
    CHECK(in + SX_SSH_MAX_WAITING - 1 == SX_SSH_MAX_CONNECTIONS);
    sx_ssh_guard_leave(g, "10.0.0.4", 0);
    CHECK(sx_ssh_guard_connect(g, "10.0.0.4") == 0);
    CHECK(sx_ssh_guard_connect(NULL, "x") == -1);
    sx_ssh_guard_destroy(g);
}

static void test_guard_delays(void)
{
    SxSshGuard *g = sx_ssh_guard_create();
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 1000) == 0);
    CHECK(sx_ssh_guard_try(g, "a", "LANE2", 1000) == 1000); /* the address's second */
    CHECK(sx_ssh_guard_try(g, "b", "lane1", 1000) == 1000); /* the user's second, any case */
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 1000) == 2000);
    for (int i = 0; i < 30; i++)
    {
        (void)sx_ssh_guard_try(g, "a", "LANE1", 2000);
    }
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 2000) == SX_SSH_DELAY_MAX_MS);
    CHECK(sx_ssh_guard_try(g, "c", "LANE1", 2000) == SX_SSH_DELAY_MAX_MS); /* another address */
    CHECK(sx_ssh_guard_try(g, "c", "LANE9", 2000) == 1000);
    sx_ssh_guard_logged_in(g, "a", "LANE1");
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 2000) == 0);
    /* Forgotten after a time without tries. */
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 2000 + SX_SSH_FORGET_MS - 1) == 1000);
    CHECK(sx_ssh_guard_try(g, "a", "LANE1", 2000 + 2 * SX_SSH_FORGET_MS) == 0);
    /* More names than places: the one tried longest ago is forgotten, no other. */
    for (int i = 0; i < 400; i++)
    {
        char name[16];
        (void)snprintf(name, sizeof name, "U%d", i);
        (void)sx_ssh_guard_try(g, "d", name, 2000 + 2 * SX_SSH_FORGET_MS + (uint64_t)i);
    }
    CHECK(sx_ssh_guard_try(g, "d", "U0", 2001 + 2 * SX_SSH_FORGET_MS + 400) == SX_SSH_DELAY_MAX_MS);
    sx_ssh_guard_destroy(g);
}

/* ---- keys ---- */

/* The keys of text, as numbers with a blank after each. idle: nothing came after it. */
static const char *keys_of(const char *text, size_t n, bool lf, bool idle)
{
    static char out[256];
    SxXterm x = {.lf_is_return = lf};
    size_t at = 0;
    out[0] = '\0';
    for (size_t i = 0; i < n; i++)
    {
        uint16_t k[2];
        const int got = sx_xterm_byte(&x, (uint8_t)text[i], k);
        for (int j = 0; j < got; j++)
        {
            at += (size_t)snprintf(out + at, sizeof out - at, "%x ", (unsigned)k[j]);
        }
    }
    if (idle && sx_xterm_idle(&x))
    {
        (void)snprintf(out + at, sizeof out - at, "esc");
    }
    return out;
}

#define KEYS(text, lf, idle) keys_of(text, sizeof text - 1, lf, idle)

static void test_xterm_keys(void)
{
    CHECK(strcmp(KEYS("aZ\r\x7f\x08\x03\n", false, false), "61 5a d 8 8 3 a ") == 0);
    CHECK(strcmp(KEYS("\x1b[A\x1b[B\x1b[C\x1b[D", false, true), "100 101 103 102 ") == 0);
    CHECK(strcmp(KEYS("\x1bOA\x1bOH\x1bOF", false, true), "100 104 105 ") == 0);
    CHECK(strcmp(KEYS("\x1b[H\x1b[F\x1b[1~\x1b[4~\x1b[3~", false, true),
                 "104 105 104 105 106 ") == 0);
    CHECK(strcmp(KEYS("\x1b", false, true), "esc") == 0);
    CHECK(strcmp(KEYS("\x1b", false, false), "") == 0);
    CHECK(strcmp(KEYS("\x1bq", false, true), "1b 71 ") == 0);
    CHECK(strcmp(KEYS("\x1b\x1b", false, true), "1b esc") == 0);
    /* Other sequences are dropped whole: function keys, a paste's marks, a mouse report. */
    CHECK(strcmp(KEYS("\x1b[15~\x1bOP\x1b[200~x\x1b[201~\x1b[<0;3;4M", false, true), "78 ") == 0);
    CHECK(strcmp(KEYS("\x1b[1", false, true), "") == 0); /* broken off */
    CHECK(strcmp(KEYS("\x1b[1\r", false, true), "d ") == 0);
    CHECK(strcmp(KEYS("\xc3\xa5\0b", false, true), "62 ") == 0); /* not 7-bit; NUL */
    CHECK(strcmp(KEYS("a\nb\r\nc\r", true, true), "61 d 62 d 63 d ") == 0);
    char big[64] = "\x1b[99999999999999999999A";
    CHECK(strcmp(keys_of(big, strlen(big), false, true), "100 ") == 0);
}

static void test_terminal_types(void)
{
    CHECK(sx_line_terminal_type("xterm-256color") == 6);
    CHECK(sx_line_terminal_type("vt100") == 6);
    CHECK(sx_line_terminal_type("XTERM") == 6);
    CHECK(sx_line_terminal_type("dumb") == 0);
    CHECK(sx_line_terminal_type("") == 0);
    CHECK(sx_line_terminal_type(NULL) == 0);
}

/* ---- options ---- */

static int opts(const char *const *args, int n, SxSshOptions *o)
{
    char *argv[8] = {(char *)"sintranx"};
    char why[128];
    for (int i = 0; i < n; i++)
    {
        argv[i + 1] = (char *)args[i];
    }
    const int rc = sx_ssh_options(n + 1, argv, o, why, sizeof why);
    CHECK((rc == 0) == (why[0] == '\0'));
    return rc;
}

#define OPTS(o, ...)                                                                           \
    opts((const char *const[]){__VA_ARGS__},                                                   \
         (int)(sizeof((const char *const[]){__VA_ARGS__}) / sizeof(char *)), o)

static void test_options(void)
{
    SxSshOptions o;
    CHECK(OPTS(&o, "--root", "x") == 0 && !o.on);
    CHECK(OPTS(&o, "--ssh") == 0 && o.on && o.port == 22 && strcmp(o.address, "127.0.0.1") == 0);
    CHECK(OPTS(&o, "--ssh-port", "2022") == 0 && o.on && o.port == 2022);
    CHECK(OPTS(&o, "--ssh", "--ssh-address", "0.0.0.0") == 0 && o.on &&
          strcmp(o.address, "0.0.0.0") == 0);
    CHECK(OPTS(&o, "--ssh-port", "0") == -1);
    CHECK(OPTS(&o, "--ssh-port", "70000") == -1);
    CHECK(OPTS(&o, "--ssh-port", "22x") == -1);
    CHECK(OPTS(&o, "--ssh-port") == -1);
    CHECK(OPTS(&o, "--ssh-address") == -1);
}

/* Owner, 2026-12-04: plain --ssh uses the port and address saved in the service record;
 * --ssh-port and --ssh-address take their place for that run only. */
static void test_options_record(void)
{
    SxSshOptions o;
    SxSshOptions m;
    char why[128];
    CHECK(OPTS(&o, "--ssh") == 0 && !o.port_set && !o.address_set);
    CHECK(sx_ssh_options_merge(&o, "2222", "0.0.0.0", &m, why, sizeof why) == 0 &&
          m.port == 2222 && strcmp(m.address, "0.0.0.0") == 0);
    CHECK(sx_ssh_options_merge(&o, NULL, NULL, &m, why, sizeof why) == 0 && m.port == 22 &&
          strcmp(m.address, "127.0.0.1") == 0);
    CHECK(OPTS(&o, "--ssh", "--ssh-port", "2022") == 0 && o.port_set && !o.address_set);
    CHECK(sx_ssh_options_merge(&o, "2222", "0.0.0.0", &m, why, sizeof why) == 0 &&
          m.port == 2022 && strcmp(m.address, "0.0.0.0") == 0);
    CHECK(OPTS(&o, "--ssh-address", "10.0.0.1") == 0 && !o.port_set && o.address_set);
    CHECK(sx_ssh_options_merge(&o, "2222", "0.0.0.0", &m, why, sizeof why) == 0 &&
          m.port == 2222 && strcmp(m.address, "10.0.0.1") == 0);
    /* A bad saved port is refused, named; never replaced by the default. */
    CHECK(OPTS(&o, "--ssh") == 0);
    CHECK(sx_ssh_options_merge(&o, "22x", NULL, &m, why, sizeof why) == -1 &&
          strstr(why, "22x") != NULL);
    /* ... but an override on the line does not need it. */
    CHECK(OPTS(&o, "--ssh-port", "2022") == 0);
    CHECK(sx_ssh_options_merge(&o, "22x", NULL, &m, why, sizeof why) == 0 && m.port == 2022);
}

/* ---- the host key ---- */

/* The root and the dump folder ndmonlib makes beside it (<root>-DUMPS, ndmonlib 590a44b). */
static void remove_tree(const char *dir)
{
    (void)sx_tree_remove(dir);
    char dumps[600];
    (void)snprintf(dumps, sizeof dumps, "%s-DUMPS", dir);
    (void)sx_tree_remove(dumps);
}

static void test_host_key(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxsshk") == 0);
    char conf[SX_TEMP_DIR_MAX + 8];
    (void)snprintf(conf, sizeof conf, "%s/conf", dir);
    char path[1100];
    char print[128] = "";
    char again[128] = "";
    char why[256] = "";
    const mode_t before = umask(0);
    CHECK(sx_ssh_key(conf, path, sizeof path, print, sizeof print, why, sizeof why) == 0);
    (void)umask(before);
    struct stat st;
    CHECK(strncmp(print, "SHA256:", 7) == 0);
    CHECK(stat(path, &st) == 0 && (st.st_mode & 0777u) == 0600u);
    CHECK(stat(conf, &st) == 0 && (st.st_mode & 0777u) == 0700u);
    /* The same key at the next start. */
    CHECK(sx_ssh_key(conf, path, sizeof path, again, sizeof again, why, sizeof why) == 0);
    CHECK(strcmp(print, again) == 0);
    /* Others may read it: refused, also not replaced. */
    CHECK(chmod(path, 0644) == 0);
    CHECK(sx_ssh_key(conf, path, sizeof path, again, sizeof again, why, sizeof why) == -1);
    CHECK(strstr(why, "only its owner") != NULL);
    CHECK(chmod(path, 0600) == 0);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL && fputs("not a key\n", f) >= 0 && fclose(f) == 0);
    CHECK(sx_ssh_key(conf, path, sizeof path, again, sizeof again, why, sizeof why) == -1);
    CHECK(strstr(why, "not an ed25519 host key") != NULL);
    remove_tree(dir);
}

/* ---- the server ---- */

static SxSshAnswer test_check(void *ctx, const char *user, const char *text)
{
    (void)ctx;
    if (strcasecmp(user, "LANE1") == 0)
    {
        return (strcmp(text, "secret1") == 0) ? SX_SSH_RIGHT : SX_SSH_WRONG;
    }
    if (strcasecmp(user, "LANE2") == 0)
    {
        return (strcmp(text, "secret2") == 0) ? SX_SSH_RIGHT : SX_SSH_WRONG;
    }
    return (strcasecmp(user, "NOPASS") == 0) ? SX_SSH_NO_PASSWORD : SX_SSH_NO_USER;
}

static int write_text(const char *dir, const char *name, const char *text)
{
    char path[600];
    const int k = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (k < 0 || (size_t)k >= sizeof path)
    {
        return -1;
    }
    FILE *f = fopen(path, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs(text, f);
    return fclose(f);
}

static void put_be16(FILE *f, uint16_t v)
{
    (void)fputc((v >> 8u) & 0xFFu, f);
    (void)fputc(v & 0xFFu, f);
}

/* A :BPUN that starts at 1000B. The preamble gives the start after 125001B, as LOAD-BINARY reads it
 * (ndmonlib a6d2b59, sintranx BUGS S98, nd-lang docs/measurements/bpun-start-s98-2026-12-13.md):
 * without 125001B the file gives END OF FILE and does not start, and the tests that wait for this
 * program's text waited for ever (ctest TIMEOUT). The preamble text is the one of test_run.c's
 * write_probe_bpun (nd-lang docs/measurements/load-place-goto-2026-12-10.md section 1). */
static int write_bpun(const char *dir, const char *name, const uint16_t *words, uint16_t n)
{
    char path[600];
    const int k = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (k < 0 || (size_t)k >= sizeof path)
    {
        return -1;
    }
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs("\r\n001000/\r\n000000\r\n125001\r\n001000\r\n001000!", f);
    put_be16(f, 01000);
    put_be16(f, n);
    uint16_t sum = 0;
    for (uint16_t i = 0; i < n; i++)
    {
        put_be16(f, words[i]);
        sum = (uint16_t)(sum + words[i]);
    }
    put_be16(f, sum);
    put_be16(f, 0);
    return fclose(f);
}

static int copy_file(const char *from, const char *dir, const char *name)
{
    char path[600];
    const int k = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (k < 0 || (size_t)k >= sizeof path)
    {
        return -1;
    }
    FILE *in = (from != NULL) ? fopen(from, "rb") : NULL;
    FILE *out = fopen(path, "wb");
    if (in == NULL || out == NULL)
    {
        return -1;
    }
    char buf[4096];
    for (size_t n = fread(buf, 1, sizeof buf, in); n > 0; n = fread(buf, 1, sizeof buf, in))
    {
        (void)fwrite(buf, 1, n, out);
    }
    (void)fclose(in);
    return fclose(out);
}

/* Prints OK, ends. */
static const uint16_t OK_PROGRAM[] = {0171001, 0170400 | 'O', 0153002, 0170400,
                                      0170400 | 'K', 0153002, 0170400, 0153000};
/* Prints ?, reads a byte, writes it, ends. */
static const uint16_t ECHO_PROGRAM[] = {0171001, 0170400 | '?', 0153002, 0170400, 0171001, 0153001,
                                        0170400, 0171001,       0153002, 0170400, 0153000};
/* Writes [\]{|} and a [ with the parity bit set, ends. */
#define PUT(c) 0171001, 0170400 | (c), 0153002, 0170400
static const uint16_t TEXT_PROGRAM[] = {PUT('['), PUT('\\'),      PUT(']'), PUT('{'),
                                        PUT('|'), PUT('}'), 0171001, 044004, 0153002,
                                        0170400,  0153000,  0333};
/* Writes X for ever: SAT 1, SAA 'X', MON 2, SAA 0, JMP *-4. */
static const uint16_t FLOOD_PROGRAM[] = {0171001, 0170400 | 'X', 0153002, 0170400, 0124000 | 0374};

/* A root with users, a file each and programs. */
static void fill_root(const char *dir)
{
    char sub[600];
    CHECK(write_text(dir, "USERS.JSON",
                     "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                     "{\"name\":\"LANE1\",\"directory_index\":0,\"user_index\":1},"
                     "{\"name\":\"LANE2\",\"directory_index\":0,\"user_index\":2},"
                     "{\"name\":\"NOPASS\",\"directory_index\":0,\"user_index\":3}]}\n") == 0);
    static const char *const USERS[] = {"SYSTEM", "LANE1", "LANE2"};
    for (size_t i = 0; i < 3; i++)
    {
        (void)snprintf(sub, sizeof sub, "%s/%s", dir, USERS[i]);
        CHECK(sx_mkdir(sub, 0700) == 0);
        CHECK(write_text(sub, "OWN.DATA", "x") == 0);
    }
    (void)snprintf(sub, sizeof sub, "%s/SYSTEM", dir);
    CHECK(write_bpun(sub, "OK.BPUN", OK_PROGRAM, sizeof OK_PROGRAM / 2) == 0);
    CHECK(write_bpun(sub, "ECHO.BPUN", ECHO_PROGRAM, sizeof ECHO_PROGRAM / 2) == 0);
    CHECK(write_bpun(sub, "TEXT.BPUN", TEXT_PROGRAM, sizeof TEXT_PROGRAM / 2) == 0);
    CHECK(write_bpun(sub, "FLOOD.BPUN", FLOOD_PROGRAM, sizeof FLOOD_PROGRAM / 2) == 0);
    CHECK(copy_file(getenv("SX_TEST_DOM"), sub, "TRAP2.DOM") == 0);
    CHECK(copy_file(getenv("SX_TEST_WINDOW_DOM"), sub, "WINDOW.DOM") == 0);
    /* TAB with the PC meaning (shell.c, LINE-EDITOR.json): test_ssh_client.py's
     * test_size lists the command names with TAB TAB. SINTRAN's meaning, the default, is tested
     * in test_shell.c. */
    (void)snprintf(sub, sizeof sub, "%s/SINTRANX", dir);
    CHECK(sx_mkdir(sub, 0755) == 0);
    (void)snprintf(sub, sizeof sub, "%s/SINTRANX/settings", dir);
    CHECK(sx_mkdir(sub, 0755) == 0);
    CHECK(write_text(dir, "SINTRANX/settings/LINE-EDITOR.json",
                     "{\"line_editor_shared_keys\": \"pc\"}\n") == 0);
}

/* A SINTRAN system to log in to. */
typedef struct
{
    char dir[SX_TEMP_DIR_MAX];
    SxKernel *k;
    SxRunner *r;
    SxWinService *w;
    SxLogins *logins;
    SxTasks *tasks;
    SxProcTable *procs;
} Sys;

static void sys_up(Sys *y)
{
    char why[256] = "";
    CHECK(sx_temp_dir_make(y->dir, sizeof y->dir, "sxssh") == 0);
    fill_root(y->dir);
    y->k = sx_kernel_start();
    CHECK(sx_core_start(y->k, y->dir) == 0);
    y->r = sx_runner_create(y->k, y->dir, why, sizeof why);
    CHECK(y->r != NULL);
    y->w = sx_win_create();
    y->logins = sx_logins_create();
    y->tasks = sx_tasks_create(y->logins);
    y->procs = sx_procs_create(y->w, y->tasks, y->logins);
    CHECK(y->procs != NULL);
    sx_runner_set_procs(y->r, y->procs);
}

static void sys_down(Sys *y)
{
    SxLoginInfo left[4];
    CHECK(sx_logins_list(y->logins, left, 4) == 0);
    CHECK(sx_procs_count(y->procs) == 0);
    CHECK(sx_tasks_count(y->tasks, SX_TASK_USER) == 0);
    CHECK(sx_tasks_count(y->tasks, SX_TASK_SYSTEM) == 0);
    sx_runner_destroy(y->r);
    sx_procs_destroy(y->procs);
    sx_tasks_destroy(y->tasks);
    sx_logins_destroy(y->logins);
    sx_win_destroy(y->w);
    CHECK(sx_core_stop(y->k) == 0);
    sx_kernel_stop(y->k);
    remove_tree(y->dir);
}

/* A line's wake: text to take, or its shell ended. */
static void wake(void *ctx)
{
    SDL_SignalSemaphore(ctx);
}

/* Wait until that much text has not been taken. ctest's time limit ends a run that hangs. */
static void wait_text(SxLine *l, SDL_Semaphore *woken, size_t most)
{
    while (sx_line_waiting(l) < most && !sx_line_finished(l))
    {
        SDL_WaitSemaphore(woken);
    }
}

/* Take text until what came since the last take has the character. */
static bool take_until(SxLine *l, SDL_Semaphore *woken, char ch)
{
    char buf[512];
    for (;;)
    {
        const size_t n = sx_line_take(l, buf, sizeof buf);
        if (memchr(buf, ch, n) != NULL)
        {
            return true;
        }
        if (n == 0 && sx_line_finished(l))
        {
            return false;
        }
        if (n == 0)
        {
            SDL_WaitSemaphore(woken);
        }
    }
}

/* A port that cannot be opened is said in plain words, never another port tried: here one that
 * another socket holds (the "needs extra rights" case depends on the machine's settings for
 * ports below 1024 and is not tested here). */
static void test_port_problem(void)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(fd >= 0);
    struct sockaddr_in sa = {.sin_family = AF_INET, .sin_port = 0};
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(fd, 1) == 0);
    socklen_t n = sizeof sa;
    CHECK(getsockname(fd, (struct sockaddr *)&sa, &n) == 0);
    const unsigned port = ntohs(sa.sin_port);
    char why[256] = "";
    CHECK(sx_ssh_port_problem(port, "127.0.0.1", why, sizeof why) == -1);
    char want[64];
    (void)snprintf(want, sizeof want, "another program already uses port %u", port);
    CHECK(strstr(why, want) != NULL);
    (void)close(fd);
    why[0] = '\0';
    CHECK(sx_ssh_port_problem(port, "127.0.0.1", why, sizeof why) == 0 && why[0] == '\0');
    CHECK(sx_ssh_port_problem(port, "no.such.address", why, sizeof why) == -1);
    CHECK(strstr(why, "no.such.address") != NULL);
}

static int setting(const char *text, SxSshOptions *o)
{
    char why[256] = "";
    *o = (SxSshOptions){.on = false, .port = SX_SSH_PORT, .address = SX_SSH_ADDRESS};
    const int rc = sx_ssh_setting_text(text, strlen(text), o, why, sizeof why);
    CHECK((rc == 0) == (why[0] == '\0'));
    return rc;
}

static void test_setting_text(void)
{
    SxSshOptions o;
    CHECK(setting("", &o) == 0 && !o.on && o.port == 22);
    CHECK(setting("ON=YES\r\n", &o) == 0 && o.on && strcmp(o.address, "127.0.0.1") == 0);
    CHECK(setting("on=yes\nport=2022\n\nADDRESS=0.0.0.0", &o) == 0 && o.on && o.port == 2022 &&
          strcmp(o.address, "0.0.0.0") == 0);
    CHECK(setting("\xcfN=YES\x8d\n", &o) == 0 && o.on); /* with parity bits */
    static const char *const BAD[] = {"ON=YES\nX=1", "PORT=0",  "PORT=-1", "PORT=70000", "PORT=1x",
                                      "ADDRESS=",    "ON=MAY", "ON=YES ", "\x01"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
    {
        CHECK(setting(BAD[i], &o) == -1 && !o.on && o.port == 22);
    }
}

/* The file counts only when nobody but SYSTEM may change it. */
static void test_setting_file(void)
{
    Sys y;
    sys_up(&y);
    char sub[600];
    char why[256];
    SxSshOptions o = {.on = false, .port = SX_SSH_PORT, .address = SX_SSH_ADDRESS};
    CHECK(sx_ssh_setting(y.k, &o, why, sizeof why) == 0 && !o.on); /* there is none */
    (void)snprintf(sub, sizeof sub, "%s/SYSTEM", y.dir);
    CHECK(write_text(sub, "SSH.SXCF", "ON=YES\nPORT=2022\n") == 0);
    CHECK(sx_ssh_setting(y.k, &o, why, sizeof why) == 0 && o.on && o.port == 2022);
    o.on = false;
    /* Public write: refused, named. */
    CHECK(write_text(sub, "SSH.SXCF.xat", "{\"rights\": 3199}\n") == 0);
    CHECK(sx_ssh_setting(y.k, &o, why, sizeof why) == -1 && !o.on);
    CHECK(strstr(why, "may change it") != NULL);
    CHECK(write_text(sub, "SSH.SXCF.xat", "not json") == 0);
    CHECK(sx_ssh_setting(y.k, &o, why, sizeof why) == -1 && !o.on);
    sys_down(&y);
}

/* The line by itself: a program that writes for ever waits when nobody takes the text, and the
 * line closes under it. */
static void test_line_flood(void)
{
    Sys y;
    sys_up(&y);
    char why[256];
    SDL_Semaphore *woken = SDL_CreateSemaphore(0);
    const SxLineStart start = {y.r, y.tasks, "LANE1", 0, "test", "xterm", wake, woken};
    SxLine *l = sx_line_open(&start, why, sizeof why);
    CHECK(l != NULL);
    char buf[1024];
    static const char LINE[] = "FLOOD:BPUN\r";
    CHECK(sx_line_put(l, (const uint8_t *)LINE, sizeof LINE - 1) == sizeof LINE - 1);
    wait_text(l, woken, SX_LINE_HIGH);
    CHECK(!sx_line_finished(l));
    /* Keys are taken in all the same, up to the room for them. */
    CHECK(sx_line_put(l, (const uint8_t *)"z", 1) == 1);
    size_t typed = 1;
    while (typed < 5000 && sx_line_put(l, (const uint8_t *)"z", 1) == 1)
    {
        typed++;
    }
    CHECK(typed <= SX_CONSOLE_KEYS);
    /* The kernel thread is not held up by it. */
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(y.r, c, "LANE2", 0);
    CHECK(s != NULL);
    CHECK(sx_session_command(y.r, s, "LIST-FILES", ",TERMINAL", why, sizeof why) == 0);
    sx_session_destroy(y.r, s);
    sx_console_destroy(c);
    /* The program waits: what is there is the limit and one call's text. */
    CHECK(sx_line_waiting(l) < SX_LINE_HIGH + 4096u);
    size_t all = 0;
    for (size_t n = sx_line_take(l, buf, sizeof buf); n > 0 && all < 4u * SX_LINE_HIGH;
         n = sx_line_take(l, buf, sizeof buf))
    {
        all += n;
    }
    CHECK(all >= SX_LINE_HIGH);
    CHECK(!sx_line_overrun(l));
    CHECK(!sx_line_finished(l));
    sx_line_close(l); /* ends the program */
    SDL_DestroySemaphore(woken);
    sys_down(&y);
}

/* Typed ahead and not read when the line drops: not carried out. */
static void test_line_drop_drops_typeahead(void)
{
    Sys y;
    sys_up(&y);
    char why[256];
    SDL_Semaphore *woken = SDL_CreateSemaphore(0);
    const SxLineStart start = {y.r, y.tasks, "LANE1", 0, "test", "xterm", wake, woken};
    SxLine *l = sx_line_open(&start, why, sizeof why);
    CHECK(l != NULL);
    /* The program asks for no key, so the line behind it stays in the keys. */
    static const char LINES[] = "FLOOD:BPUN\rCREATE-FILE LATE:DATA,0\r";
    CHECK(sx_line_put(l, (const uint8_t *)LINES, sizeof LINES - 1) == sizeof LINES - 1);
    wait_text(l, woken, SX_LINE_HIGH);
    sx_line_close(l);
    char made[600];
    struct stat st;
    (void)snprintf(made, sizeof made, "%s/LANE1/LATE.DATA", y.dir);
    CHECK(stat(made, &st) != 0);
    /* Not dropped, the same line makes the file: the program ends by its own. */
    l = sx_line_open(&start, why, sizeof why);
    CHECK(l != NULL);
    static const char KEPT[] = "ECHO:BPUN\r";
    static const char REST[] = "qCREATE-FILE LATE:DATA,0\rLOGOUT\r"; /* LOGOUT ends the line; EXIT is a program name */
    CHECK(sx_line_put(l, (const uint8_t *)KEPT, sizeof KEPT - 1) == sizeof KEPT - 1);
    CHECK(take_until(l, woken, '?'));
    CHECK(sx_line_put(l, (const uint8_t *)REST, sizeof REST - 1) == sizeof REST - 1);
    char seen[2048];
    size_t got = 0;
    for (;;)
    {
        const size_t n = sx_line_take(l, seen + got, sizeof seen - 1u - got);
        got += n;
        if (n == 0 && sx_line_finished(l))
        {
            break;
        }
        if (n == 0)
        {
            SDL_WaitSemaphore(woken);
        }
    }
    seen[got] = '\0';
    sx_line_close(l);
    /* Lane 2 (SINTRAN III VSX/500 L, probe TECH: prints ?, reads one byte with MON 1, writes it,
     * ends; QSET-TERMINAL-TYPE,,6 RETURN GET-TERMINAL-TYPE RETURN typed in one go while it read):
     * "?QQ", then "@SET-TERMINAL-TYPE,,6" and "@GET-TERMINAL-TYPE" - the rest of the line after the
     * one byte and the line after it ran at the next @ prompts, each echoed when read, not when
     * typed (nd-lang docs/measurements/type-ahead-2026-12-09.md section 4). */
    const char *q = strstr(seen, "qq");
    CHECK(q != NULL);
    const char *cf = strstr(seen, "@CREATE-FILE LATE:DATA,0");
    CHECK(cf != NULL && q != NULL && cf > q);
    /* echoed once, when the @ read it: not when typed during the program */
    CHECK(strstr(seen, "CREATE-FILE") == cf + 1);
    CHECK(cf != NULL && strstr(cf + 2, "CREATE-FILE") == NULL);
    CHECK(cf != NULL && strstr(cf, "@LOGOUT") != NULL);
    CHECK(stat(made, &st) == 0);
    SDL_DestroySemaphore(woken);
    sys_down(&y);
}

static const char *script(void)
{
    static char path[600];
    (void)snprintf(path, sizeof path, "%s/tests/test_ssh_client.py",
                   (getenv("SX_TEST_SRC") != NULL) ? getenv("SX_TEST_SRC") : ".");
    return path;
}

static bool have_client(void)
{
    return access("/usr/bin/ssh", X_OK) == 0 && access("/usr/bin/python3", X_OK) == 0;
}

/* Run the client's tests. Returns its exit code. */
static int run_client(unsigned port, const char *dir)
{
    char text[16];
    (void)snprintf(text, sizeof text, "%u", port);
    const pid_t pid = fork();
    if (pid == 0)
    {
        execl("/usr/bin/python3", "python3", "-B", script(), text, dir, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
    {
        return -1;
    }
    return WEXITSTATUS(status);
}

static void test_server(void)
{
    if (!have_client())
    {
        printf("NOT RUN ssh_server: no ssh client or no python3 in /usr/bin\n");
        return;
    }
    Sys y;
    sys_up(&y);
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxsshc") == 0);
    char why[256] = "";
    const SxSshHost host = {y.r, y.tasks, y.logins, test_check, NULL, dir};
    SxSshOptions o = {.on = true, .port = 0, .address = "127.0.0.1"};
    SxSsh *s = sx_ssh_start(&o, &host, why, sizeof why);
    CHECK(s != NULL);
    CHECK(sx_ssh_port(s) != 0);
    CHECK(strncmp(sx_ssh_fingerprint(s), "SHA256:", 7) == 0);
    /* A taken port is said, and no other is taken. */
    o.port = sx_ssh_port(s);
    CHECK(sx_ssh_start(&o, &host, why, sizeof why) == NULL);
    CHECK(strstr(why, "port") != NULL);
    CHECK(run_client(sx_ssh_port(s), dir) == 0);
    sx_ssh_stop(s);
    sys_down(&y);
    remove_tree(dir);
}

/* Without a password check nobody is let in. */
static void test_no_check(void)
{
    if (!have_client())
    {
        printf("NOT RUN ssh_no_check: no ssh client\n");
        return;
    }
    Sys y;
    sys_up(&y);
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxsshc") == 0);
    char why[256] = "";
    const SxSshHost host = {y.r, y.tasks, y.logins, NULL, NULL, dir};
    const SxSshOptions o = {.on = true, .port = 0, .address = "127.0.0.1"};
    SxSsh *s = sx_ssh_start(&o, &host, why, sizeof why);
    CHECK(s != NULL);
    char cmd[1024];
    (void)snprintf(cmd, sizeof cmd,
                   "SSH_ASKPASS=/bin/true SSH_ASKPASS_REQUIRE=force DISPLAY=:none /usr/bin/ssh -F "
                   "/dev/null -T -p %u -o UserKnownHostsFile=%s/known -o GlobalKnownHostsFile="
                   "/dev/null -o StrictHostKeyChecking=accept-new -o PubkeyAuthentication=no -o "
                   "NumberOfPasswordPrompts=1 NOPASS@127.0.0.1 </dev/null >/dev/null 2>&1",
                   sx_ssh_port(s), dir);
    const int rc = system(cmd);
    CHECK(WIFEXITED(rc) && WEXITSTATUS(rc) == 255);
    sx_ssh_stop(s);
    sys_down(&y);
    remove_tree(dir);
}

const TestCase ssh_tests[] = {
    {"ssh_guard_limits", test_guard_limits},
    {"ssh_guard_delays", test_guard_delays},
    {"ssh_xterm_keys", test_xterm_keys},
    {"ssh_terminal_types", test_terminal_types},
    {"ssh_options", test_options},
    {"ssh_options_record", test_options_record},
    {"ssh_host_key", test_host_key},
    {"ssh_port_problem", test_port_problem},
    {"ssh_setting_text", test_setting_text},
    {"ssh_setting_file", test_setting_file},
    {"ssh_line_flood", test_line_flood},
    {"ssh_line_drop", test_line_drop_drops_typeahead},
    {"ssh_no_check", test_no_check},
    {"ssh_server", test_server},
    {NULL, NULL},
};
