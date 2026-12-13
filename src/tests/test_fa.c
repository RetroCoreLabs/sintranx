/*
 * test_fa.c - the COSMOS file server in sintranx (cosmos/fa.h): a captured read and a captured
 * write replayed through sintranx's one XMSG kernel and its kernel thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The captures are libxmsg's (src/external/ndmonlib/external/libxmsg extras/tests/vectors
 * fa_read_d100_d102.h, fa_write_d100_d102.h: a D100 client and the D102 file server, from RetroIO
 * DOC/captures/FA-READ-WRITE-2026-08-04). sintranx plays D102 (system number 102 in XMSG.json),
 * the client is on system 100 behind a fake network table (MonXmsgNetOps), as ndmonlib's own
 * test_fa_service.c does with a bare kernel. Each client message is handed to the kernel in a
 * kernel call; the server's answers come out through the fake send, made on the kernel thread
 * after that call (sx_kernel_add_after), and are compared with the real server's byte for byte,
 * leaving out what test_fa_service.c leaves out (the last byte after F2 00 FF, and the object entry
 * words of a file-information reply that are still open).
 */
#define _XOPEN_SOURCE 700 /* nftw, mkdtemp */
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sx_host.h"
#include "core.h"
#include "fa.h"
#include "kernel.h"
#include "mon_fa_service.h" /* FA_DATA_MESSAGE_SIZE and the rest, through libcosmos fa_server.h */
#include "mon_xmsg.h"
#include "run.h"
#include "service_file.h"
#include "services.h"
#include "tasks.h"
#include "test.h"
#include "vectors/fa_read_d100_d102.h"
#include "vectors/fa_write_d100_d102.h"

#define N_OF(a)     (sizeof(a) / sizeof((a)[0]))
#define MAX_BODY    1100u
#define QUEUE       16u
#define CLIENT_PORT 0x0123u /* the client's port word, as test_fa_service.c */
#define SERVER_SYS  102u
#define CLIENT_SYS  100u

/* ---- what the kernel sends (on the kernel thread; read by the test between calls) ---- */

typedef struct
{
    MonXmsgNetSend s;
    uint8_t b[MAX_BODY];
} Sent;
static Sent s_sent[QUEUE];
static unsigned s_head;
static unsigned s_tail;
static int s_overflow;

static int net_send(void *ctx, const MonXmsgNetSend *s, const char **why)
{
    (void)ctx;
    (void)why;
    if (s_tail - s_head >= QUEUE || s->length > MAX_BODY)
    {
        s_overflow = 1;
        return 1;
    }
    Sent *m = &s_sent[s_tail++ % QUEUE];
    m->s = *s;
    memcpy(m->b, s->body, s->length);
    m->s.body = m->b;
    return 1;
}

static int net_reachable(void *ctx, uint16_t system)
{
    (void)ctx;
    return system == CLIENT_SYS;
}

static int net_link_start(void *ctx, uint16_t lu, const char **why)
{
    (void)ctx;
    (void)lu;
    *why = "no link in this test";
    return MON_XMSG_NOT_BUILT;
}

static int set_net_call(void *arg)
{
    (void)arg;
    MonXmsgNetOps ops;
    memset(&ops, 0, sizeof ops);
    ops.send = net_send;
    ops.reachable = net_reachable;
    ops.link_start = net_link_start;
    mon_xmsg_set_net(mon_xmsg_system(), &ops);
    return 0;
}

static int clear_net_call(void *arg)
{
    (void)arg;
    mon_xmsg_set_net(mon_xmsg_system(), NULL);
    return 0;
}

/* One client message into the kernel: the first as a letter by name, the rest to the session port. */
typedef struct
{
    MonXmsgNetSend in;
    bool letter;
} In;

static int in_call(void *arg)
{
    In *m = arg;
    return m->letter ? mon_xmsg_net_letter(mon_xmsg_system(), &m->in)
                     : mon_xmsg_net_deliver(mon_xmsg_system(), &m->in);
}

/* Is *FA-SERVER in XROUT's name table? */
static int named_call(void *arg)
{
    (void)arg;
    const MonXroutName *t = mon_xmsg_xrout_names(mon_xmsg_system());
    static const char name[] = "*FA-SERVER";
    for (unsigned i = 0; t != NULL && i < MON_XROUT_NAMES; i++)
    {
        if (t[i].used && t[i].len == sizeof name - 1u && memcmp(t[i].name, name, t[i].len) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static bool named(SxKernel *k)
{
    int rc = 0;
    return sx_kernel_call(k, named_call, NULL, &rc) == 0 && rc == 1;
}

static size_t hex(const char *h, uint8_t *out)
{
    size_t n = 0;
    while (h[0] != '\0' && h[1] != '\0' && n < MAX_BODY)
    {
        unsigned v = 0;
        (void)sscanf(h, "%2x", &v);
        out[n++] = (uint8_t)v;
        h += 2;
    }
    return n;
}

/* The 64-byte object entry inside a file-information reply (8C 42 B0 40 <64>), or -1. */
static long entry_at(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i + 4u + 64u <= n; i++)
    {
        if (b[i] == 0x8C && b[i + 1] == 0x42 && b[i + 2] == 0xB0 && b[i + 3] == 0x40)
        {
            return (long)(i + 4u);
        }
    }
    return -1;
}

/* As test_fa_service.c compares: the object entry's header word and everything past its name and
 * type are left out (the object entry words are open, ndmonlib BUGS M90). */
static bool same(const uint8_t *ours, size_t on, const uint8_t *real, size_t rn)
{
    if (on != rn)
    {
        return false;
    }
    const long e = entry_at(real, rn);
    for (size_t i = 0; i < rn; i++)
    {
        if (e >= 0 && (i == (size_t)e || i == (size_t)e + 1u ||
                       (i >= (size_t)e + 22u && i < (size_t)e + 64u)))
        {
            continue;
        }
        if (i == rn - 1u && rn >= 4u && real[rn - 4] == 0xF2 && real[rn - 3] == 0x00 &&
            real[rn - 2] == 0xFF)
        {
            continue;
        }
        if (ours[i] != real[i])
        {
            printf("  byte %u: ours %02X, real %02X\n", (unsigned)i, ours[i], real[i]);
            return false;
        }
    }
    return true;
}

/* Play one capture: true when every server message equals the real one, in order, and nothing
 * more was sent. */
static bool replay(SxKernel *k, const FaVectorEvent *ev, size_t n)
{
    s_head = 0;
    s_tail = 0;
    s_overflow = 0;
    uint16_t session_word = 0;
    for (size_t i = 0; i < n; i++)
    {
        uint8_t b[MAX_BODY];
        const size_t len = hex(ev[i].hex, b);
        if (ev[i].who == 'C')
        {
            In m;
            memset(&m, 0, sizeof m);
            m.in.dst_system = SERVER_SYS;
            m.in.src_system = CLIENT_SYS;
            m.in.src_port = CLIENT_PORT;
            m.in.body = b;
            m.in.length = (uint32_t)len;
            m.in.xmcsm = (uint16_t)len;
            m.letter = (i == 0u);
            m.in.dst_port = m.letter ? 0u : session_word;
            m.in.frame_flags = m.letter ? 0x86u : 0x82u;
            m.in.role = m.letter ? 0xE4u : 0x84u;
            int st = 0;
            if (sx_kernel_call(k, in_call, &m, &st) != 0 || st != 1)
            {
                printf("  event %u: the kernel took it with %d\n", (unsigned)i, st);
                return false;
            }
            continue;
        }
        if (s_head == s_tail)
        {
            printf("  event %u: the real server sent a message, ours none\n", (unsigned)i);
            return false;
        }
        const Sent *m = &s_sent[s_head++ % QUEUE];
        if (i == 1u)
        {
            session_word = m->s.src_port;
        }
        if (!same(m->b, m->s.length, b, len) || m->s.dst_system != CLIENT_SYS ||
            m->s.dst_port != CLIENT_PORT || m->s.src_port != session_word)
        {
            printf("  event %u: our message differs (%u bytes, real %u)\n", (unsigned)i,
                   (unsigned)m->s.length, (unsigned)len);
            return false;
        }
    }
    return s_head == s_tail && s_overflow == 0;
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static int write_file(const char *dir, const char *name, const char *text)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs(text, f);
    return fclose(f);
}

/* The read capture's file, PATCH-FILE:OUT, 17905 bytes (the open's length 45F1h), from its data
 * messages, as test_fa_service.c makes it. */
static void put_read_file(const char *dir)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM/PATCH-FILE.OUT", dir);
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return;
    }
    uint8_t b[MAX_BODY];
    size_t left = 0x45F1u;
    for (size_t i = 0; i < N_OF(k_fa_read_events) && left > 0u; i++)
    {
        if (k_fa_read_events[i].who != 'S' || hex(k_fa_read_events[i].hex, b) != FA_DATA_MESSAGE_SIZE)
        {
            continue;
        }
        const size_t take = (left < FA_DATA_BYTES) ? left : FA_DATA_BYTES;
        (void)fwrite(b + FA_ENVELOPE_SIZE, 1, take, f);
        left -= take;
    }
    (void)fclose(f);
}

/* The write left the client's bytes in the root: 17905 of them. */
static bool written_right(const char *dir)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM/WRTEST1.OUT", dir);
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        printf("  WRTEST1:OUT is not in the root\n");
        return false;
    }
    static uint8_t got[0x5000];
    const size_t n = fread(got, 1, sizeof got, f);
    (void)fclose(f);
    uint8_t b[MAX_BODY];
    size_t at = 0;
    bool equal = true;
    for (size_t i = 0; i < N_OF(k_fa_write_events); i++)
    {
        if (k_fa_write_events[i].who != 'C' ||
            hex(k_fa_write_events[i].hex, b) != FA_DATA_MESSAGE_SIZE)
        {
            continue;
        }
        for (size_t j = 0; j < FA_DATA_BYTES && at < n; j++, at++)
        {
            equal = equal && (got[at] == b[FA_ENVELOPE_SIZE + j]);
        }
    }
    return n == 0x45F1u && at == n && equal;
}

typedef struct
{
    char dir[32];
    SxKernel *k;
    SxRunner *r;
    SxTasks *tasks;
    SxServices *services;
    SxServiceFiles *files;
} World;

static void world_up(World *w)
{
    memset(w, 0, sizeof *w);
    (void)snprintf(w->dir, sizeof w->dir, "/tmp/sxfaXXXXXX");
    CHECK(mkdtemp(w->dir) != NULL);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SINTRANX", w->dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", w->dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM", w->dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_file(w->dir, "SINTRANX/settings/XMSG.json",
                     "{\"system_number\": 102, \"system_name\": \"D102\"}\n") == 0);
    CHECK(write_file(w->dir, "USERS.JSON",
                     "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0},"
                     "{\"name\":\"GUEST\",\"directory_index\":0,\"user_index\":1}]}\n") == 0);
    put_read_file(w->dir);
    w->k = sx_kernel_start();
    CHECK(sx_core_start(w->k, w->dir) == 0);
    char why[512] = "";
    w->r = sx_runner_create(w->k, w->dir, why, sizeof why);
    CHECK(w->r != NULL);
    w->tasks = sx_tasks_create(NULL);
    w->services = sx_services_create(w->tasks);
    w->files = sx_service_files_open(w->r);
    CHECK(w->files != NULL);
    const SxServiceStore store = {sx_service_files_store, w->files};
    sx_services_set_store(w->services, &store);
    CHECK(sx_fa_service_add(w->services, w->files, w->k) == 0);
    CHECK(sx_kernel_call(w->k, set_net_call, NULL, NULL) == 0);
}

static void world_down(World *w)
{
    char why[256];
    SxServiceState st = SX_SERVICE_STOPPED;
    if (sx_services_state(w->services, SX_FA_SERVICE, &st) == 0 && st == SX_SERVICE_RUNNING &&
        sx_services_stop_begin(w->services, SX_FA_SERVICE, "SYSTEM", why, sizeof why) == 0)
    {
        sx_services_stop_run(w->services, SX_FA_SERVICE, NULL);
    }
    (void)sx_kernel_call(w->k, clear_net_call, NULL, NULL);
    sx_services_destroy(w->services);
    sx_service_files_close(w->files);
    sx_tasks_destroy(w->tasks);
    sx_runner_destroy(w->r);
    CHECK(sx_core_stop(w->k) == 0);
    sx_kernel_stop(w->k);
    (void)nftw(w->dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* Off (a new record: MANUAL, no settings): nothing is named *FA-SERVER, and a start without the
 * required token is refused by name. The record file is made. */
static void test_fa_off_names_nothing(void)
{
    World w;
    world_up(&w);
    char why[512] = "";
    char path[600];
    struct stat st;
    (void)snprintf(path, sizeof path, "%s/SINTRANX/services/FASERV.json", w.dir);
    CHECK(stat(path, &st) == 0);
    SxServiceRecord r;
    CHECK(sx_services_record(w.services, SX_FA_SERVICE, &r) == 0 && r.start == SX_SERVICE_MANUAL);
    CHECK(!sx_fa_serving(w.k));
    CHECK(!named(w.k));
    CHECK(sx_services_start(w.services, SX_FA_SERVICE, "SYSTEM", why, sizeof why) == -1 &&
          strstr(why, "token") != NULL);
    CHECK(!named(w.k));
    world_down(&w);
}

/* On, through the service manager: *FA-SERVER is named; the captured read and write equal the
 * real server's messages; the written file holds the client's bytes; after the stop the name is
 * gone. */
static void test_fa_on_read_and_write(void)
{
    World w;
    world_up(&w);
    char why[512] = "";
    CHECK(sx_services_set_param(w.services, SX_FA_SERVICE, "SYSTEM", "token", "90BB", why,
                                sizeof why) == 0);
    CHECK(sx_services_set_param(w.services, SX_FA_SERVICE, "SYSTEM", "conversation", "42",
                                why, sizeof why) == 0);
    CHECK(sx_services_start(w.services, SX_FA_SERVICE, "SYSTEM", why, sizeof why) == 0);
    CHECK(sx_fa_serving(w.k));
    CHECK(named(w.k));
    CHECK(replay(w.k, k_fa_read_events, N_OF(k_fa_read_events)));
    /* The write capture's conversation is 0044h (test_fa_service.c): the next after 0042h and
     * 0043h; a fresh start from 44 gives it. */
    sx_fa_stop(w.k);
    CHECK(!named(w.k));
    CHECK(sx_fa_start(w.k, "90BB", "44", why, sizeof why, why, sizeof why) == 0);
    CHECK(replay(w.k, k_fa_write_events, N_OF(k_fa_write_events)));
    CHECK(written_right(w.dir));
    char stop[300];
    sx_fa_stop_text(w.k, stop, sizeof stop);
    CHECK(stop[0] == '\0');
    sx_fa_stop(w.k);
    CHECK(!named(w.k));
    world_down(&w);
}

/* BUGS S64: a case the server stops by name (ndmonlib mon_fa_service_run: a message on a session
 * port from another port than the client's, not measured) stops the server, and the service
 * manager hears it: FASERV shows stopped with the text, and SYSTEM can start it again. */
static void test_fa_stop_by_name_shows_stopped(void)
{
    World w;
    world_up(&w);
    char why[512] = "";
    CHECK(sx_services_set_param(w.services, SX_FA_SERVICE, "SYSTEM", "token", "90BB", why,
                                sizeof why) == 0);
    CHECK(sx_services_set_param(w.services, SX_FA_SERVICE, "SYSTEM", "conversation", "42",
                                why, sizeof why) == 0);
    CHECK(sx_services_start(w.services, SX_FA_SERVICE, "SYSTEM", why, sizeof why) == 0);
    /* The read capture's connect letter; the server's answer gives the session port. Its bytes
     * are not compared: the conversation number counts on from the tests before. */
    s_head = 0;
    s_tail = 0;
    s_overflow = 0;
    uint8_t b[MAX_BODY];
    size_t len = hex(k_fa_read_events[0].hex, b);
    In m;
    memset(&m, 0, sizeof m);
    m.in.dst_system = SERVER_SYS;
    m.in.src_system = CLIENT_SYS;
    m.in.src_port = CLIENT_PORT;
    m.in.body = b;
    m.in.length = (uint32_t)len;
    m.in.xmcsm = (uint16_t)len;
    m.letter = true;
    m.in.frame_flags = 0x86u;
    m.in.role = 0xE4u;
    int st = 0;
    CHECK(sx_kernel_call(w.k, in_call, &m, &st) == 0 && st == 1);
    CHECK(s_head != s_tail);
    const uint16_t session_word = s_sent[s_head % QUEUE].s.src_port;
    CHECK(k_fa_read_events[2].who == 'C');
    len = hex(k_fa_read_events[2].hex, b);
    memset(&m, 0, sizeof m);
    m.in.dst_system = SERVER_SYS;
    m.in.src_system = CLIENT_SYS;
    m.in.src_port = CLIENT_PORT + 1u; /* not the client's port */
    m.in.dst_port = session_word;
    m.in.body = b;
    m.in.length = (uint32_t)len;
    m.in.xmcsm = (uint16_t)len;
    m.in.frame_flags = 0x82u;
    m.in.role = 0x84u;
    CHECK(sx_kernel_call(w.k, in_call, &m, &st) == 0);
    CHECK(!sx_fa_serving(w.k));
    SxServiceState state = SX_SERVICE_RUNNING;
    CHECK(sx_services_state(w.services, SX_FA_SERVICE, &state) == 0 &&
          state == SX_SERVICE_STOPPED);
    char problem[512] = "";
    CHECK(sx_services_problem(w.services, SX_FA_SERVICE, problem, sizeof problem) == 0 &&
          strstr(problem, "another port than the client's") != NULL);
    CHECK(sx_services_start(w.services, SX_FA_SERVICE, "SYSTEM", why, sizeof why) == 0);
    CHECK(sx_fa_serving(w.k));
    world_down(&w);
}

const TestCase fa_tests[] = {
    {"fa_off_names_nothing", test_fa_off_names_nothing},
    {"fa_on_read_and_write", test_fa_on_read_and_write},
    /* Last: the conversation number it used is not given back (the next start counts on). */
    {"fa_stop_by_name_shows_stopped", test_fa_stop_by_name_shows_stopped},
    {NULL, NULL},
};
