/*
 * test_tad.c - TADADM in sintranx (tad/tad.h): CONNECT-TO's letters against a running sintranx
 * kernel, from ESCAPE to the disconnect.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The partner is a second XMSG task on the same ndmonlib XMSG kernel (sintranx's one system, number
 * 100, named LANE2 as on lane 2), driven from this thread through kernel calls, as a CONNECT-TO
 * running on this sintranx would be. Its letters are the measured ones (nd-lang
 * docs/measurements/tad-driver-wire-2026-12-07.md sections 1-5, tad-login-lane2-2026-12-07.md
 * section 6), the same bytes ndmonlib's test_tad_driver.c plays; the letters the driver sends back
 * are compared byte for byte where they hold no date. A partner on another system is not used:
 * ndmonlib stops TADADM's 28-byte answer to it by name (its BUGS.md M80 item 2).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "sx_host.h"
#include "core.h"
#include "kernel.h"
#include "mon_session.h"
#include "ndmon/mon_slicer.h"
#include "mon_tad.h"
#include "mon_xmsg.h"
#include "proc.h"
#include "run.h"
#include "tad.h"
#include "tasks.h"
#include "sx_files.h"
#include "test.h"
#include "wincall.h"

enum
{
    CONN = 21 /* the partner's XMSG task */
};

/* Section 1 and 2 (the partner's), from ndmonlib test/unit/test_tad_driver.c. */
static const uint8_t k_letter[] = {0x00, 0x41, 0x00, 0x11, 0xFF, 0x07, '*', 'T', 'A', 'D', 'A',
                                   'D',  'M',  0x00, 0xFE, 0x05, 'L',  'A', 'N', 'E', '2'};
static const uint8_t k_request[] = {0x00, 0x00, 0x00, 0x09, 0x06, 0x00, 0x1B,
                                    0x00, 0x1C, 0x01, 0x00, 0xFF, 0x00};
static const uint8_t k_setup[] = {0x00, 0x00, 0x00, 0x0F, 0x0C, 0x01, 0x08, 0x0D, 0x02, 0x00,
                                  0x00, 0x0F, 0x01, 0x1B, 0x1F, 0x03, 0x4C, 0x01, 0x04};
static const uint8_t k_dumm[] = {0x00, 0x00, 0x00, 0x02, 0x18, 0x00};
static const uint8_t k_esca[] = {0x00, 0x00, 0x00, 0x02, 0x08, 0x00};
static const uint8_t k_esrs[] = {0x00, 0x00, 0x00, 0x02, 0x20, 0x00};
static const uint8_t k_rese[] = {0x00, 0x00, 0x00, 0x02, 0x16, 0x00};
/* 7RESE at an ESCAPE in a program that has written nothing yet: the CR LF after its command line has not
 * gone (a program's first letter starts 01 02 0D 0A and goes only when full), so it goes in one letter
 * with 7RESE at its end (nd-lang docs/measurements/tad-output-loop-lane2-2026-12-13.md sections 2 and 3,
 * run tl4: `00 00 00 4E | 01 4A + 74 X | 16 00`). */
static const uint8_t k_rese_crlf[] = {0x00, 0x00, 0x00, 0x06, 0x01, 0x02, 0x0D, 0x0A, 0x16, 0x00};
static const uint8_t k_reco[] = {0x00, 0x00, 0x00, 0x02, 0x17, 0x00};
static const uint8_t k_cers[] = {0x00, 0x00, 0x00, 0x02, 0x21, 0x00};
static const uint8_t k_dcon[] = {0x00, 0x00, 0x00, 0x02, 0x09, 0x00};
/* Section 3 */
static const uint8_t k_in_system[] = {0x00, 0x00, 0x00, 0x09, 0x01, 0x07, 0x53,
                                      0x59, 0x53, 0xD4, 0xC5, 0x4D, 0x8D};
static const uint8_t k_out_name[] = {0x00, 0x00, 0x00, 0x0B, 0x01, 0x02, 0x0D, 0x0A,
                                     0x13, 0x02, 0x00, 0x03, 0x0E, 0x01, 0x00};
static const uint8_t k_out_password[] = {0x00, 0x00, 0x00, 0x12, 0x01, 0x0A, 'P',  'A',
                                         'S',  'S',  'W',  'O',  'R',  'D',  ':',  ' ',
                                         0x00, 0x03, 0x01, 0xFF, 0x02, 0x00};
static const uint8_t k_in_cr[] = {0x00, 0x00, 0x00, 0x03, 0x01, 0x01, 0x8D};
static const uint8_t k_out_ok[] = {0x00, 0x00, 0x00, 0x13, 0x01, 0x02, 0x0D, 0x0A,
                                   0x00, 0x03, 0x01, 0x01, 0x01, 0x02, 'O',  'K',
                                   0x13, 0x02, 0x00, 0x06, 0x0E, 0x01, 0x01};
static const uint8_t k_out_prompt[] = {0x00, 0x00, 0x00, 0x0E, 0x01, 0x02, 0x0D, 0x0A, 0x13,
                                       0x02, 0x00, 0x0A, 0x01, 0x02, 'R',  '@',  0x02, 0x00};
static const uint8_t k_in_who[] = {0x00, 0x00, 0x00, 0x0C, 0x01, 0x0A, 0xD7, 0x48,
                                   0xCF, 0x2D, 0xC9, 0x53, 0x2D, 0xCF, 0x4E, 0x8D};
/* A program name typed on the TAD: TADHI and CR, even parity in bit 7 as the partner sends it
 * (the form of k_in_who). */
static const uint8_t k_in_tadhi[] = {0x00, 0x00, 0x00, 0x08, 0x01, 0x06, 0xD4,
                                     0x41, 0x44, 0x48, 0xC9, 0x8D};
/* TADLOOP and CR: a program that never ends by itself. */
static const uint8_t k_in_tadloop[] = {0x00, 0x00, 0x00, 0x0A, 0x01, 0x08, 0xD4, 0x41,
                                       0x44, 0xCC, 0xCF, 0xCF, 0x50, 0x8D};
/* TADLOOP.PROG: JMP * at 1000B, a loop that never ends by itself. */
static const uint16_t k_tadloop[] = {0124000};

/* TADHI.PROG: prints "OK" on its terminal, then leaves; loaded and started at 1000B (the
 * PROGRAM of test_run.c). */
static const uint16_t k_tadhi[] = {0171001, 0170400 | 'O', 0153002, 0170400,
                                   0170400 | 'K', 0153002, 0170400, 0153000};

static void put_be16(FILE *f, uint16_t w)
{
    (void)fputc(w >> 8, f);
    (void)fputc(w & 0xFF, f);
}

/* A 1-bank :PROG file of words at 1000B, started at 1000B: the 512-byte header block (start,
 * restart, Bank 1 first and last, Bank 2 177777B/0 = none, words 6 and 7 zero; nd100x
 * src/ndlib/load_prog.c), the words, then zeros to the end of the 2048-byte page. Real SINTRAN
 * III VSX/500 L (lane 2, 2026-12-13, files of exactly these bytes put with ndtool) ran both:
 * TADHI printed OK and came back to @, TADLOOP ran until ESCAPE ("USER BREAK AT 1000B"). The
 * block-form BPUN written here before was refused by LOAD-BINARY with END OF FILE (BUGS S87). */
static int write_prog(const char *path, const uint16_t *words, uint16_t n)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    const uint16_t header[8] = {01000, 01000, 01000, (uint16_t)(01000 + n - 1), 0177777, 0, 0, 0};
    for (int i = 0; i < 8; i++)
    {
        put_be16(f, header[i]);
    }
    for (int i = 8; i < 256; i++)
    {
        put_be16(f, 0);
    }
    for (uint16_t i = 0; i < n; i++)
    {
        put_be16(f, words[i]);
    }
    for (int i = 256 + n; i % 1024 != 0; i++)
    {
        put_be16(f, 0);
    }
    return (fclose(f) == 0) ? 0 : -1;
}

/* Section 5 */
static const uint8_t k_in_logout[] = {0x00, 0x00, 0x00, 0x09, 0x01, 0x07, 0xCC,
                                      0xCF, 0x47, 0xCF, 0x55, 0xD4, 0x8D};
static const uint8_t k_out_reset[] = {0x00, 0x00, 0x00, 0x0D, 0x00, 0x04, 0x03, 0x00, 0x00,
                                      0x00, 0x00, 0x03, 0x01, 0x00, 0x0E, 0x01, 0x00};
static const uint8_t k_out_exit[] = {0x00, 0x00, 0x00, 0x12, 0x01, 0x0C, 0x0D, 0x0A,
                                     '-',  '-',  'E',  'X',  'I',  'T',  '-',  '-',
                                     0x0D, 0x0A, 0x13, 0x02, 0x00, 0x0B};
static const uint8_t k_out_cesc1[] = {0x00, 0x00, 0x00, 0x03, 0x0E, 0x01, 0x01};

/* The partner's side: everything through kernel calls on sintranx's kernel thread. */
typedef struct
{
    SxKernel *k;
    SxTad *tad;
    uint16_t port;      /* the partner's port */
    uint32_t tad_magic; /* the TAD's port */
    /* one call */
    const uint8_t *in;
    uint32_t in_n;
    uint32_t to;
    bool xrout;
    uint8_t got[300];
    uint32_t got_n;
    uint32_t from;
    int rc;
} Peer;

static int open_call(void *arg)
{
    Peer *p = arg;
    return mon_xmsg_open(mon_xmsg_system(), CONN, &p->port);
}

static int send_call(void *arg)
{
    Peer *p = arg;
    MonXmsg *k = mon_xmsg_system();
    uint16_t msg = 0;
    uint32_t written = 0;
    if (mon_xmsg_get(k, CONN, 300u, &msg) != 1 ||
        mon_xmsg_write(k, CONN, 0u, p->in, p->in_n, 0, &written) != 1 || written != p->in_n)
    {
        return -1;
    }
    if (p->xrout)
    {
        return mon_xmsg_send_xrout(k, CONN, MON_XF_OPT_SEC, p->port);
    }
    return mon_xmsg_send(k, CONN, MON_XF_OPT_SEC, p->to, p->port);
}

/* The next letter on the partner's port: its type, 0 when none. */
static int take_call(void *arg)
{
    Peer *p = arg;
    MonXmsg *k = mon_xmsg_system();
    MonXmsgReceived r;
    memset(&r, 0, sizeof r);
    const int type = mon_xmsg_receive(k, CONN, 0u, p->port, &r);
    if (type <= 0)
    {
        return 0;
    }
    if (mon_xmsg_read(k, CONN, p->got, sizeof p->got, 0, &p->got_n) != 1)
    {
        return -1;
    }
    (void)mon_xmsg_release(k, CONN);
    p->from = r.sender_magic;
    return type;
}

/* Send a letter (to the TAD's port, or to XROUT), then wait until sintranx has done its part. */
static int put_to(Peer *p, const uint8_t *b, uint32_t n, uint32_t to, bool xrout)
{
    p->in = b;
    p->in_n = n;
    p->to = to;
    p->xrout = xrout;
    int rc = -1;
    if (sx_kernel_call(p->k, send_call, p, &rc) != 0)
    {
        return -1;
    }
    sx_tad_settle(p->tad);
    return rc;
}

static int put(Peer *p, const uint8_t *b, uint32_t n)
{
    return put_to(p, b, n, p->tad_magic, false);
}

static int take(Peer *p)
{
    int type = -1;
    sx_tad_settle(p->tad);
    if (sx_kernel_call(p->k, take_call, p, &type) != 0)
    {
        return -1;
    }
    return type;
}

static void dump(const char *what, const uint8_t *b, uint32_t n)
{
    printf("  %s (%u):", what, (unsigned)n);
    for (uint32_t i = 0; i < n; i++)
    {
        printf(" %02X", b[i]);
    }
    printf("\n");
}

/* The next letter is from the TAD's port and equals want. */
static bool next_is(Peer *p, const uint8_t *want, uint32_t n)
{
    if (take(p) <= 0)
    {
        printf("  no letter\n");
        return false;
    }
    if (p->from != p->tad_magic || p->got_n != n || memcmp(p->got, want, n) != 0)
    {
        dump("got", p->got, p->got_n);
        dump("want", want, n);
        return false;
    }
    return true;
}

/* The next letter is the 6-byte header-only FCh or FDh from TADADM (its second port). */
static bool tadadm_next(Peer *p, uint8_t type)
{
    return take(p) > 0 && p->got_n == 6u && p->got[4] == type && p->from != p->tad_magic;
}

static bool nothing_more(Peer *p)
{
    const int t = take(p);
    if (t > 0)
    {
        dump("more", p->got, p->got_n);
    }
    return t == 0;
}

/* Does the text of a data letter hold s? */
/* The next letter, waiting up to ms for it: a program on a TAD runs on its own thread, which
 * sx_tad_settle does not wait for. */
static int take_wait(Peer *p, unsigned ms)
{
    for (unsigned waited = 0;; waited += 10u)
    {
        const int type = take(p);
        if (type != 0 || waited >= ms)
        {
            return type;
        }
        const struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, NULL);
    }
}

static bool letter_has(const Peer *p, const char *s)
{
    const size_t n = strlen(s);
    for (uint32_t i = 0; i + n <= p->got_n; i++)
    {
        if (memcmp(&p->got[i], s, n) == 0)
        {
            return true;
        }
    }
    return false;
}

/* What the slicer is told about the TAD's session (terminal `lu`), on the kernel thread. */
typedef struct
{
    uint16_t lu;
    int found;
    MonSlicerNow now;
} SlicerJob;

static int slicer_call(void *arg)
{
    SlicerJob *j = arg;
    for (MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == j->lu)
        {
            j->found = (sx_runner_slicer_now(m, &j->now) == 0);
            return 0;
        }
    }
    return 0;
}

/* Bytes from another terminal to the TAD's terminal (the runner's terminal-output hook, as
 * ndmonlib's mon_terminal_put_other calls it), on the kernel thread. */
typedef struct
{
    uint16_t lu;
    const char *text;
} OtherJob;

static int other_output_call(void *arg)
{
    const OtherJob *j = arg;
    sx_runner_terminal_output(NULL, j->lu, (const uint8_t *)j->text, strlen(j->text));
    return 0;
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

static void test_tad_commands_without_start(void)
{
    char out[300];
    CHECK(sx_tad_command(NULL, "WHO-IS-ON", "", out, sizeof out) == 1);
    CHECK(sx_tad_command(NULL, "START-TADADM", "", out, sizeof out) == -1);
}

/* The link ends at the moment a TAD's program session has been made and is not yet the TAD's
 * (sx_tad_set_prog_start_hook): the disconnect letter is given from the hook, on the host's own
 * thread, without the settle of put (that thread is the one settle would wait for). */
typedef struct
{
    Peer *p;
    SDL_AtomicInt done;
    bool linked_after; /* the session still holds the closed link's console */
    int rc;
} RaceJob;

static void race_hook(void *ctx, SxSession *s)
{
    RaceJob *rj = ctx;
    rj->p->in = k_dcon;
    rj->p->in_n = sizeof k_dcon;
    rj->p->to = rj->p->tad_magic;
    rj->p->xrout = false;
    rj->rc = -1;
    if (sx_kernel_call(rj->p->k, send_call, rj->p, &rj->rc) != 0)
    {
        rj->rc = -2;
    }
    rj->linked_after = sx_session_tad_linked(s);
    SDL_SetAtomicInt(&rj->done, 1);
}

/* CONNECT-TO's whole session: connect, ESCAPE, log-in, WHO-IS-ON, LOGOUT, disconnect. With race,
 * after WHO-IS-ON the link ends while a program is being started (race_hook) and the run ends. */
static void tad_session(bool race)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtad") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SINTRANX", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_file(dir, "SINTRANX/settings/XMSG.json",
                     "{\"system_number\": 100, \"system_name\": \"LANE2\"}\n") == 0);
    CHECK(write_file(dir, "USERS.JSON",
                     "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n") ==
          0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/TADHI.PROG", dir);
    CHECK(write_prog(path, k_tadhi, (uint16_t)(sizeof k_tadhi / sizeof k_tadhi[0])) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/TADLOOP.PROG", dir);
    CHECK(write_prog(path, k_tadloop, (uint16_t)(sizeof k_tadloop / sizeof k_tadloop[0])) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxTasks *tasks = sx_tasks_create(NULL);
    /* The process table the runner needs for a program (test_run.c procs_up), with its own task
     * list, so the TAD's user rows are counted alone. */
    SxWinService *win = sx_win_create();
    SxTasks *prog_tasks = sx_tasks_create(NULL);
    SxProcTable *procs = sx_procs_create(win, prog_tasks, NULL);
    CHECK(procs != NULL);
    sx_runner_set_procs(r, procs);
    SxTad *tad = sx_tad_create(r);
    CHECK(tad != NULL);
    sx_tad_set_tasks(tad, tasks);
    sx_runner_set_tad(r, tad);
    char out[2048];
    char stop[400];

    /* @TADADM before the start: lane 2's two lines (their line ends NOT MEASURED). */
    CHECK(sx_tad_command(tad, "TADADM", "", out, sizeof out) == 0 &&
          strstr(out, "NOT POSSIBLE") != NULL);
    CHECK(sx_tad_command(tad, "START-TADADM", "", out, sizeof out) == 0 && out[0] == '\0');
    sx_tad_settle(tad);
    CHECK(sx_tad_running(tad));

    Peer p;
    memset(&p, 0, sizeof p);
    p.k = k;
    p.tad = tad;
    int rc = 0;
    CHECK(sx_kernel_call(k, open_call, &p, &rc) == 0 && rc == 1);

    /* The connect letter to *TADADM at LANE2 through XROUT, then the request (section 6). */
    CHECK(put_to(&p, k_letter, sizeof k_letter, 0u, true) == 1);
    const int fb = take(&p);
    sx_tad_stop_text(tad, stop, sizeof stop);
    if (fb <= 0)
    {
        printf("  no free/busy answer; TADADM's stop: %s\n", stop);
    }
    CHECK(fb > 0 && p.got_n == 12u); /* free/busy */
    CHECK(put_to(&p, k_request, sizeof k_request, p.from, false) == 1);
    CHECK(take(&p) > 0 && p.got_n == 28u); /* 7CORS */
    p.tad_magic = ((uint32_t)p.got[8] << 24) | ((uint32_t)p.got[9] << 16) |
                  ((uint32_t)p.got[10] << 8) | p.got[11];
    const uint16_t lu = (uint16_t)((p.got[20] << 8) | p.got[21]);
    CHECK(lu >= 768u);
    CHECK(next_is(&p, k_dumm, sizeof k_dumm));

    /* ESCAPE at ENTER (section 2). */
    CHECK(put(&p, k_setup, sizeof k_setup) == 1 && nothing_more(&p));
    CHECK(put(&p, k_esca, sizeof k_esca) == 1);
    CHECK(next_is(&p, k_esrs, sizeof k_esrs));
    CHECK(next_is(&p, k_rese, sizeof k_rese));
    CHECK(put(&p, k_reco, sizeof k_reco) == 1 && next_is(&p, k_rese, sizeof k_rese));
    CHECK(put(&p, k_reco, sizeof k_reco) == 1);
    CHECK(tadadm_next(&p, 0xFD));
    /* The banner letter: 7BMMX 01 0000, 7ECKM 01, the banner; it ends "ENTER " and 7RFI. */
    CHECK(take(&p) > 0 && p.from == p.tad_magic && p.got_n > 20u &&
          memcmp(&p.got[4], (const uint8_t[]){0x00, 0x04, 0x03, 0x01, 0x00, 0x00, 0x00, 0x03,
                                              0x01, 0x01, 0x01},
                 11u) == 0 &&
          memcmp(&p.got[p.got_n - 12u], (const uint8_t[]){0x01, 0x08, '\r', '\n', 'E', 'N', 'T',
                                                          'E', 'R', ' '},
                 10u) == 0 &&
          p.got[p.got_n - 2u] == 0x02u);

    /* The log-in (section 3): SYSTEM, no password. */
    CHECK(put(&p, k_in_system, sizeof k_in_system) == 1 &&
          next_is(&p, k_out_name, sizeof k_out_name) && nothing_more(&p));
    CHECK(put(&p, k_cers, sizeof k_cers) == 1 &&
          next_is(&p, k_out_password, sizeof k_out_password));
    CHECK(put(&p, k_in_cr, sizeof k_in_cr) == 1);
    CHECK(tadadm_next(&p, 0xFC));
    CHECK(next_is(&p, k_out_ok, sizeof k_out_ok));
    CHECK(nothing_more(&p)); /* the prompt waits for 7CERS */
    CHECK(sx_tasks_count(tasks, SX_TASK_USER) == 1u);
    CHECK(put(&p, k_cers, sizeof k_cers) == 1 &&
          next_is(&p, k_out_prompt, sizeof k_out_prompt));

    /* One command: WHO-IS-ON lists the TAD's terminal and the user. */
    char number[8];
    (void)snprintf(number, sizeof number, "%u", (unsigned)lu);
    CHECK(put(&p, k_in_who, sizeof k_in_who) == 1);
    bool listed = false;
    for (int i = 0; i < 4 && take(&p) > 0; i++)
    {
        listed = listed || (letter_has(&p, number) && letter_has(&p, "SYSTEM"));
        if (p.got_n > 6u && memcmp(&p.got[p.got_n - 4u], (const uint8_t[]){'R', '@', 0x02, 0x00},
                                   4u) == 0)
        {
            break; /* the prompt came */
        }
        if (p.got_n >= 3u && p.got[p.got_n - 3u] == 0x0Eu && p.got[p.got_n - 1u] == 0x01u)
        {
            CHECK(put(&p, k_cers, sizeof k_cers) == 1);
        }
    }
    CHECK(listed);

    if (race)
    {
        RaceJob rj;
        memset(&rj, 0, sizeof rj);
        rj.p = &p;
        sx_tad_set_prog_start_hook(tad, race_hook, &rj);
        CHECK(put(&p, k_in_tadhi, sizeof k_in_tadhi) == 1);
        for (int i = 0; i < 2000 && SDL_GetAtomicInt(&rj.done) == 0; i++)
        {
            const struct timespec ts = {0, 10000000L};
            (void)nanosleep(&ts, NULL);
        }
        sx_tad_set_prog_start_hook(tad, NULL, NULL);
        sx_tad_settle(tad);
        if (rj.linked_after)
        {
            printf("  link ended at the program's start: the session still holds the link\n");
        }
        CHECK(SDL_GetAtomicInt(&rj.done) == 1 && rj.rc == 1 && !rj.linked_after);
        sx_tad_stop_text(tad, stop, sizeof stop);
        CHECK(stop[0] == '\0');
        CHECK(sx_tad_command(tad, "STOP-TADADM", "", out, sizeof out) == 0);
        sx_runner_set_tad(r, NULL);
        sx_tad_destroy(tad);
        sx_tasks_destroy(tasks);
        sx_runner_destroy(r);
        sx_procs_destroy(procs);
        sx_tasks_destroy(prog_tasks);
        sx_win_destroy(win);
        CHECK(sx_core_stop(k) == 0);
        sx_kernel_stop(k);
        CHECK(sx_tree_remove(dir) == 0);
        return;
    }

    /* A program typed on the TAD (PLAN G14 steps 2 and 3): it runs in the TAD's session, on a
     * thread of its own, writes OK to the link, and the prompt follows its end. */
    CHECK(put(&p, k_in_tadhi, sizeof k_in_tadhi) == 1);
    bool printed = false;
    bool prompted = false;
    for (int i = 0; i < 8 && take_wait(&p, 20000u) > 0; i++)
    {
        printed = printed || letter_has(&p, "OK");
        if (p.got_n > 6u && memcmp(&p.got[p.got_n - 4u], (const uint8_t[]){'R', '@', 0x02, 0x00},
                                   4u) == 0)
        {
            prompted = true;
            break;
        }
        if (p.got_n >= 3u && p.got[p.got_n - 3u] == 0x0Eu && p.got[p.got_n - 1u] == 0x01u)
        {
            CHECK(put(&p, k_cers, sizeof k_cers) == 1);
        }
    }
    sx_tad_stop_text(tad, stop, sizeof stop);
    if (!printed || !prompted)
    {
        printf("  TADHI on the TAD: printed %d, prompt %d; TADADM's stop: %s\n", printed, prompted,
               stop);
    }
    CHECK(printed && prompted);

    /* ESCAPE from the other system stops a running program (PLAN G14 step 4): the letters of
     * nd-lang docs/measurements/tad-driver-wire-2026-12-07.md section 4, 08 -> 20, one 16 -> 17,
     * then CR LF and the prompt. */
    CHECK(put(&p, k_in_tadloop, sizeof k_in_tadloop) == 1);
    /* The program writes nothing; the CR LF after its command line waits in the letter, which goes
     * when it is full or at a read (tad-output-loop-lane2-2026-12-13.md section 2), so at the ESCAPE
     * it goes with the 7RESE (k_rese_crlf). The program runs when the run's record is there. */
    bool running = false;
    for (int i = 0; i < 2000 && !running; i++)
    {
        running = sx_procs_count(procs) == 1u;
        const struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, NULL);
    }
    CHECK(running);
    /* The slicer follows the TAD's program (PLAN G14 leftover): it runs, an ND-100 program on the
     * CPU, not a terminal waiting for input. */
    SlicerJob sj;
    memset(&sj, 0, sizeof sj);
    sj.lu = lu;
    bool on_cpu = false;
    for (int i = 0; i < 200 && !on_cpu; i++)
    {
        CHECK(sx_kernel_call(k, slicer_call, &sj, NULL) == 0);
        on_cpu = sj.found && sj.now.state == MON_SLICER_READY && sj.now.on_cpu;
        const struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, NULL);
    }
    if (!on_cpu)
    {
        printf("  slicer on the TAD's program: found %d, state %d, on cpu %d\n", sj.found,
               (int)sj.now.state, (int)sj.now.on_cpu);
    }
    CHECK(on_cpu);
    CHECK(put(&p, k_esca, sizeof k_esca) == 1);
    bool esrs = false;
    bool rese = false;
    prompted = false;
    for (int i = 0; i < 40 && !prompted && take_wait(&p, 20000u) > 0; i++)
    {
        if (p.got_n == sizeof k_esrs && memcmp(p.got, k_esrs, sizeof k_esrs) == 0)
        {
            esrs = true;
        }
        else if (p.got_n == sizeof k_rese_crlf && memcmp(p.got, k_rese_crlf, sizeof k_rese_crlf) == 0)
        {
            rese = true;
            CHECK(put(&p, k_reco, sizeof k_reco) == 1);
        }
        else if (p.got_n > 6u &&
                 memcmp(&p.got[p.got_n - 4u], (const uint8_t[]){'R', '@', 0x02, 0x00}, 4u) == 0)
        {
            prompted = true;
        }
        else
        {
            dump("ESCAPE: a letter not looked for", p.got, p.got_n);
        }
    }
    sx_tad_stop_text(tad, stop, sizeof stop);
    if (!esrs || !rese || !prompted)
    {
        printf("  ESCAPE on the TAD: 7ESRS %d, 7RESE %d, prompt %d; TADADM's stop: %s\n", esrs, rese,
               prompted, stop);
    }
    CHECK(esrs && rese && prompted);

    /* At the prompt the slicer sees the TAD waiting for its line. */
    memset(&sj.now, 0, sizeof sj.now);
    CHECK(sx_kernel_call(k, slicer_call, &sj, NULL) == 0);
    CHECK(sj.found && sj.now.state == MON_SLICER_IO_WAIT);

    /* Bytes another terminal writes to the TAD's terminal reach the partner (PLAN G14 leftover:
     * they were dropped): written at the prompt, they leave with the TAD's next letter. */
    OtherJob oj = {lu, "QZ7"};
    CHECK(sx_kernel_call(k, other_output_call, &oj, NULL) == 0);
    CHECK(put(&p, k_in_who, sizeof k_in_who) == 1);
    bool other_seen = false;
    for (int i = 0; i < 6 && take(&p) > 0; i++)
    {
        other_seen = other_seen || letter_has(&p, "QZ7");
        if (p.got_n > 6u && memcmp(&p.got[p.got_n - 4u], (const uint8_t[]){'R', '@', 0x02, 0x00},
                                   4u) == 0)
        {
            break; /* the prompt came */
        }
        if (p.got_n >= 3u && p.got[p.got_n - 3u] == 0x0Eu && p.got[p.got_n - 1u] == 0x01u)
        {
            CHECK(put(&p, k_cers, sizeof k_cers) == 1);
        }
    }
    CHECK(other_seen);

    /* LOGOUT (section 5): the first letter (its bytes worked out from a 34-byte length, NOT
     * MEASURED) ends 7CESC 00; then the measured ones. */
    CHECK(put(&p, k_in_logout, sizeof k_in_logout) == 1);
    /* FDh goes as soon as LOGOUT has run; sent XFHIP it comes first (where lane 2 put it among
     * the driver letters is NOT MEASURED, ndmonlib BUGS.md M80). */
    CHECK(tadadm_next(&p, 0xFD));
    CHECK(take(&p) > 0 && p.from == p.tad_magic && p.got_n == 43u &&
          p.got[p.got_n - 3u] == 0x0Eu && p.got[p.got_n - 1u] == 0x00u);
    CHECK(nothing_more(&p));
    CHECK(put(&p, k_cers, sizeof k_cers) == 1 && next_is(&p, k_out_reset, sizeof k_out_reset));
    CHECK(put(&p, k_cers, sizeof k_cers) == 1 && next_is(&p, k_out_exit, sizeof k_out_exit) &&
          next_is(&p, k_out_cesc1, sizeof k_out_cesc1));
    CHECK(sx_tasks_count(tasks, SX_TASK_USER) == 0u);

    /* The disconnect: the TAD is free again, no answer. */
    CHECK(put(&p, k_dcon, sizeof k_dcon) == 1 && nothing_more(&p));
    CHECK(sx_tad_running(tad));
    sx_tad_stop_text(tad, stop, sizeof stop);
    if (stop[0] != '\0')
    {
        printf("  TADADM stopped: %s\n", stop);
    }
    CHECK(stop[0] == '\0');

    CHECK(sx_tad_command(tad, "STOP-TADADM", "", out, sizeof out) == 0);
    CHECK(!sx_tad_running(tad));
    sx_runner_set_tad(r, NULL);
    sx_tad_destroy(tad);
    sx_tasks_destroy(tasks);
    sx_runner_destroy(r);
    sx_procs_destroy(procs);
    sx_tasks_destroy(prog_tasks);
    sx_win_destroy(win);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    CHECK(sx_tree_remove(dir) == 0);
}

static void test_tad_connect_to_session(void)
{
    tad_session(false);
}

/* PLAN G14: the link ends between the program session's hook and its record on the TAD. */
static void test_tad_link_end_at_program_start(void)
{
    tad_session(true);
}

/* The fake clock of TADADM's HOLD loop: the test moves it, nothing waits. */
static uint64_t fake_ms;

static uint64_t fake_clock(void *ctx)
{
    (void)ctx;
    return fake_ms;
}

/* TADADM's HOLD loop runs on the host's clock (ndmonlib mon_tadadm_service_tick, nd-lang
 * docs/measurements/tadadm-fd-step-lane2-2026-12-08.md): the first step starts a 3 s HOLD, each
 * HOLD's end counts the counter up from -19; at 0 (19 HOLDs, 57 s) the list is made again and the
 * counter is -20. With no TAD bound the rebuild call HOLDs too. The FD to a partner on another
 * system is checked on the wire (test_link_real_app.py); here the wiring and the clock. */
static void test_tad_hold_loop_clock(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtad") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SINTRANX", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_file(dir, "SINTRANX/settings/XMSG.json",
                     "{\"system_number\": 100, \"system_name\": \"LANE2\"}\n") == 0);
    CHECK(write_file(dir, "USERS.JSON",
                     "{\"users\":[{\"name\":\"SYSTEM\",\"directory_index\":0,\"user_index\":0}]}\n") ==
          0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxTad *tad = sx_tad_create(r);
    CHECK(tad != NULL);
    sx_runner_set_tad(r, tad);
    char out[2048];
    char stop[400];

    const uint64_t t0 = 1000000u;
    fake_ms = t0;
    sx_tad_set_clock(tad, fake_clock, NULL);
    CHECK(sx_tad_command(tad, "START-TADADM", "", out, sizeof out) == 0);
    sx_tad_settle(tad);
    CHECK(sx_tad_running(tad));

    bool started = false;
    int counter = 0;
    uint32_t hold_end = 0;
    /* The own thread waits until the loop is due (ndmonlib mon_tadadm_service_wake), not on a fixed
     * poll (BUGS.md S63). It may step the loop itself whenever the fake clock is at a due time; a step
     * at the same fake time changes nothing, so the checks below read the same either way. */
    uint32_t wait = 99u;
    sx_tad_tick(tad);
    sx_tad_poll_state(tad, &started, &counter, &hold_end);
    CHECK(started && counter == -19 && hold_end == (uint32_t)(t0 + 3000u));
    /* Due exactly when the HOLD ends: 3000 ms now, 1 ms one millisecond before. */
    CHECK(sx_tad_next_wait(tad, &wait) == SX_TAD_WAIT_MS && wait == 3000u);
    fake_ms = t0 + 2999u;
    CHECK(sx_tad_next_wait(tad, &wait) == SX_TAD_WAIT_MS && wait == 1u);

    /* 3 s later: one HOLD ended. */
    fake_ms = t0 + 3000u;
    sx_tad_tick(tad);
    sx_tad_poll_state(tad, &started, &counter, &hold_end);
    CHECK(counter == -18 && hold_end == (uint32_t)(t0 + 6000u));

    /* 57 s: the 19th HOLD ended, the list is made again (empty), the counter -20. */
    fake_ms = t0 + 57000u;
    sx_tad_tick(tad);
    sx_tad_poll_state(tad, &started, &counter, &hold_end);
    CHECK(counter == -20 && hold_end == (uint32_t)(t0 + 60000u));
    CHECK(sx_tad_next_wait(tad, &wait) == SX_TAD_WAIT_MS && wait == 3000u);

    sx_tad_stop_text(tad, stop, sizeof stop);
    CHECK(stop[0] == '\0');
    CHECK(sx_tad_command(tad, "STOP-TADADM", "", out, sizeof out) == 0);
    /* Stopped: nothing is due. */
    CHECK(sx_tad_next_wait(tad, &wait) == SX_TAD_WAIT_NONE);
    sx_runner_set_tad(r, NULL);
    sx_tad_destroy(tad);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    CHECK(sx_tree_remove(dir) == 0);
}

const TestCase tad_tests[] = {
    {"tad_commands_without_start", test_tad_commands_without_start},
    {"tad_connect_to_session", test_tad_connect_to_session},
    {"tad_link_end_at_program_start", test_tad_link_end_at_program_start},
    {"tad_hold_loop_clock", test_tad_hold_loop_clock},
    {NULL, NULL},
};
