/*
 * test_run.c - unit tests for running programs (run/run.h): the program file lookup, and a
 * real ND-100 program run on nd100x with its MON calls on the kernel thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The program is a :BPUN the test writes itself, in the layout nd100x's own loader test builds
 * (nd100x tests/test_load_bpun.c make_bpun): preamble with the start address, '!', address,
 * count, the words, checksum, action 0 (start by itself). Instruction codes from nd100x
 * src/cpu/cpu_disasm.c: SAA 170400B+n, SAT 171000B+n, MON 153000B+n. MON 2B OUTBT writes the
 * byte in A to device T (1 = the terminal) and skips the next word on success
 * (ndmonlib src/handlers/mon_2B_OutByte.c); MON 0B ends the program.
 */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "sx_host.h"
#include "console.h"
#include "mon_terminal_state.h"
#include "core.h"
#include "kernel.h"
#include "mon_file_table.h"
#include "mon_host_services.h"
#include "mon_nd500_domain.h"
#include "../subsys/nd500/nd500_domain.h" /* sx_nd500_domain_info */
#include "mon_session.h"
#include "ndmon/mon_clock.h"
#include "mon_rt.h"
#include "mon_xmsg.h"
#include "ndmon/mon_command.h"
#include "ndmon/mon_command_line.h"
#include "own_commands.h"
#include "proc.h"
#include "program.h"
#include "reaper.h"
#include "run.h"
#include "shell.h"
#include "sx_files.h"
#include "nd100.h"
#include "test.h"

/* The program: prints "OK" on the terminal, then leaves. Loaded and started at 1000B. */
static const uint16_t PROGRAM[] = {
    0171001,             /* SAT 1      device 1: the terminal */
    0170400 | 'O',       /* SAA 'O' */
    0153002,             /* MON 2      OUTBT; skips the next word on success */
    0170400,             /* SAA 0      (error path, skipped) */
    0170400 | 'K',       /* SAA 'K' */
    0153002,             /* MON 2 */
    0170400,             /* SAA 0      (error path, skipped) */
    0153000,             /* MON 0      leave */
};

/* Reads one byte from the terminal and writes it back, then leaves (BUGS S11: the read must
 * wait for the session's own window, not stop for want of input). */
static const uint16_t ECHO_PROGRAM[] = {
    0171001,       /* SAT 1      device 1: the terminal */
    0170400 | '?', /* SAA '?'    a prompt, so the test types only once the program runs */
    0153002,       /* MON 2      OUTBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0171001,       /* SAT 1 */
    0153001,       /* MON 1      INBT: the byte in A; skips the next word on success */
    0170400, /* SAA 0      (error path, skipped) */
    0171001, /* SAT 1 */
    0153002, /* MON 2      OUTBT the byte back */
    0170400, /* SAA 0      (error path, skipped) */
    0153000, /* MON 0      leave */
};

/* Asks with ? and computes without end. */
static const uint16_t LOOP_PROGRAM[] = {
    0171001,       /* SAT 1 */
    0170400 | '?', /* SAA '?' */
    0153002,       /* MON 2      OUTBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0124000,       /* JMP *      to itself */
};

/* Asks with ?, then waits 60 seconds in 104B (A the address of a list of the addresses of the
 * count and the unit type; unit 2 seconds; ndmonlib mon_104B_SuspendProgram.c), then leaves.
 * Loaded at 1000B: the list is at 1011B. */
static const uint16_t HOLD_PROGRAM[] = {
    0171001,       /* 1000 SAT 1 */
    0170400 | '?', /* 1001 SAA '?' */
    0153002,       /* 1002 MON 2      OUTBT */
    0170400,       /* 1003 SAA 0      (error path, skipped) */
    0044004,       /* 1004 LDA *+4    A = 1011B, the list */
    0153104,       /* 1005 MON 104    HOLD; back at P+1 */
    0153000,       /* 1006 MON 0      leave */
    0153000,       /* 1007 MON 0 */
    0001011,       /* 1010 the list's address */
    0001013,       /* 1011 the address of the count */
    0001014,       /* 1012 the address of the unit type */
    60,            /* 1013 count 60 */
    2,             /* 1014 unit 2: seconds */
};

/* Asks with ?, reads a byte, then an illegal instruction. */
static const uint16_t FAULT_PROGRAM[] = {
    0171001,       /* SAT 1 */
    0170400 | '?', /* SAA '?' */
    0153002,       /* MON 2      OUTBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0171001,       /* SAT 1 */
    0153001,       /* MON 1      INBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0140177,       /* illegal */
};

/* Reads one byte and prints '1' when its bit 7 is set, '0' when not (BUGS S12: a typed byte
 * reaches the program with even parity in bit 7, as on lane 2; 'C' 103B is 303B there). */
static const uint16_t PARITY_PROGRAM[] = {
    0171001,       /* SAT 1 */
    0170400 | '?', /* SAA '?' */
    0153002,       /* MON 2      OUTBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0171001,       /* SAT 1 */
    0153001,       /* MON 1      INBT */
    0170400,       /* SAA 0      (error path, skipped) */
    0154471,       /* SHA SHR 7  bit 7 to bit 0 (a byte: nothing above it) */
    0172460,       /* AAA 060    '0' or '1' */
    0171001,       /* SAT 1 */
    0153002,       /* MON 2 */
    0170400,       /* SAA 0      (error path, skipped) */
    0153000,       /* MON 0      leave */
};

/* 323B SegmentOverlay with SegmentNo 0, as PLANC-100 makes it at every start (ndmonlib
 * test_mon_handlers.c, probe MONSO on lane 2: PLANC-100-A-I01 gives 0, 0, 100B, 104B, 23B, 1).
 * SegmentNo 0 with RSEGM 0 writes the program's swap copy back (SINTRAN SPLRE, WSEGX 071134B);
 * since ndmonlib 7fc878d a host without the swap-write, page-back or page-table-read helpers
 * stops there by name (BUGS M214). Back at P+1 the program prints K and leaves. Loaded at
 * 1000B: A is the list at 1010B, the list holds the addresses of the six values at 1016B. */
static const uint16_t SPLRE_PROGRAM[] = {
    0044007,       /* 1000 LDA *+7    A = 1010B, the list */
    0153323,       /* 1001 MON 323    SegmentOverlay; back at P+1 */
    0171001,       /* 1002 SAT 1 */
    0170400 | 'K', /* 1003 SAA 'K' */
    0153002,       /* 1004 MON 2      OUTBT */
    0170400,       /* 1005 SAA 0      (error path, skipped) */
    0153000,       /* 1006 MON 0      leave */
    0001010,       /* 1007 the list's address */
    0001016,       /* 1010 SegmentNo */
    0001017,       /* 1011 Page1A1 */
    0001020,       /* 1012 NoPageA1 */
    0001021,       /* 1013 Page1A2 */
    0001022,       /* 1014 NoPageA2 */
    0001023,       /* 1015 ClearFlag */
    0,             /* 1016 SegmentNo 0 */
    0,             /* 1017 Page1A1 0 */
    0100,          /* 1020 NoPageA1 100B */
    0104,          /* 1021 Page1A2 104B */
    023,           /* 1022 NoPageA2 23B */
    1,             /* 1023 ClearFlag 1 */
};

/* The process table a test gives its runner, with what the table needs. */
typedef struct
{
    SxWinService *w;
    SxTasks *tasks;
    SxProcTable *t;
} Procs;

static void procs_up(Procs *p, SxRunner *r)
{
    p->w = sx_win_create();
    p->tasks = sx_tasks_create(NULL);
    p->t = sx_procs_create(p->w, p->tasks, NULL);
    CHECK(p->t != NULL);
    sx_runner_set_procs(r, p->t);
}

/* runs: how many programs have run; each took one number and left no record behind. */
static void procs_check_and_free(Procs *p, uint32_t runs)
{
    CHECK(sx_procs_count(p->t) == 0);
    CHECK(sx_tasks_count(p->tasks, SX_TASK_USER) == 0);
    const SxProcStart s = {"NEXT", "GUEST", "native program", SX_MACHINE_NATIVE, 0, 0, 0};
    CHECK(sx_proc_start(p->t, &s) == runs + 1);
    sx_procs_destroy(p->t);
    sx_tasks_destroy(p->tasks);
    sx_win_destroy(p->w);
}

static void put_be16(FILE *f, uint16_t v)
{
    (void)fputc((v >> 8u) & 0xFFu, f);
    (void)fputc(v & 0xFFu, f);
}

/* Write the program as a :BPUN that starts at 1000B, the start given after 125001B in the preamble as
 * LOAD-BINARY reads it (S3CP 071026B-071033B; nd-lang docs/measurements/load-place-goto-2026-12-10.md
 * section 1). Without 125001B the file gives END OF FILE at the @ prompt, as on lane 2 (BUGS S98).
 * Returns 0 on success. */
static int write_bpun(const char *path, const uint16_t *words, uint16_t n)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    static const char pre[] = "\r\n001000/\r\n000000\r\n125001\r\n001000\r\n001000";
    (void)fwrite(pre, 1, sizeof pre - 1, f);
    (void)fputc('!', f);
    put_be16(f, 01000);
    put_be16(f, n);
    uint16_t sum = 0;
    for (uint16_t i = 0; i < n; i++)
    {
        put_be16(f, words[i]);
        sum = (uint16_t)(sum + words[i]);
    }
    put_be16(f, sum);
    put_be16(f, 0); /* action 0: start by itself */
    return (fclose(f) == 0) ? 0 : -1;
}

/* Removes a test's root folder with everything ndmonlib put in it (the terminal's scratch
 * file SCRATCH/SCRATCHnn:DATA stays after a session, as in SINTRAN III), and the dump folder
 * ndmonlib makes beside the root for a program a fault ended (<root>-DUMPS, ndmonlib 590a44b,
 * docs/dump-files.md). Deepest first, no symbolic links followed. */
static void remove_tree(const char *dir)
{
    (void)sx_tree_remove(dir);
    char dumps[600];
    (void)snprintf(dumps, sizeof dumps, "%s-DUMPS", dir);
    (void)sx_tree_remove(dumps);
}

/* The root's user list (ndmonlib docs/users-json.md): commands and program lookup refuse for a
 * user that is not in it. Slots as the lane-2 pack's USERS.JSON gives them. */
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

/* ---- MON 175B from ND programs (run/mon175.c) ---- */

/* Where the ND-100 program's parts are, in words from its start (1000B). */
enum
{
    W100_OPEN = 32,
    W100_MAKE = W100_OPEN + SX_WB_OPEN_SIZE / 2,
    W100_WAIT = W100_MAKE + SX_WB_CREATE_SIZE / 2,
    W100_CLOSE = W100_WAIT + SX_WB_WAIT_SIZE / 2,
    W100_TITLE = W100_CLOSE + SX_WB_CLOSE_SIZE / 2,
    W100_PTR = W100_TITLE + 2, /* the addresses of the four blocks */
    W100_WORDS = W100_PTR + 4
};

static uint16_t *w100_put(uint16_t *p, unsigned opcode, uint16_t *program, int to)
{
    *p = (uint16_t)(opcode | ((uint32_t)(to - (int)(p - program)) & 0xFFu)); /* P relative */
    return p + 1;
}

/* The program: open a window with a button, wait for a click, close, print K; F when a call
 * gives a status other than 0. timeout: of the wait, in ms. bad_block: the address of the OPEN
 * block is 177777B, which has no room for a block. Registers: window-call-design.md 2. */
static void window_program(uint16_t program[W100_WORDS], uint32_t timeout, bool bad_block)
{
    enum
    {
        LDA = 0044000,
        STA = 0004000,
        JAF = 0131400,
        MON175 = 0153175,
        FAIL = 24
    };
    memset(program, 0, W100_WORDS * sizeof program[0]);
    static const int BLOCKS[] = {W100_OPEN, W100_MAKE, W100_WAIT, W100_CLOSE};
    uint16_t *p = program;
    for (int i = 0; i < 4; i++)
    {
        p = w100_put(p, LDA, program, W100_PTR + i);
        *p++ = MON175;
        p = w100_put(p, JAF, program, FAIL);
        if (i == 0) /* the window's handle into the two blocks that name it */
        {
            p = w100_put(p, LDA, program, W100_OPEN + SX_WB_OPEN_HANDLE / 2);
            p = w100_put(p, STA, program, W100_MAKE + SX_WB_CREATE_PARENT / 2);
            p = w100_put(p, STA, program, W100_CLOSE + SX_WB_CLOSE_HANDLE / 2);
            p = w100_put(p, LDA, program, W100_OPEN + SX_WB_OPEN_HANDLE / 2 + 1);
            p = w100_put(p, STA, program, W100_MAKE + SX_WB_CREATE_PARENT / 2 + 1);
            p = w100_put(p, STA, program, W100_CLOSE + SX_WB_CLOSE_HANDLE / 2 + 1);
        }
    }
    static const uint16_t END[] = {0171001, 0170400 | 'K', 0153002, 0170400, 0153000};
    static const uint16_t BAD[] = {0171001, 0170400 | 'F', 0153002, 0170400, 0153000};
    memcpy(p, END, sizeof END);
    memcpy(&program[FAIL], BAD, sizeof BAD);

    static uint8_t bytes[W100_WORDS * 2];
    memset(bytes, 0, sizeof bytes);
    static const struct
    {
        int at;
        uint16_t function;
        uint32_t size;
    } HEAD[] = {{W100_OPEN, SX_WIN_OPEN_WINDOW, SX_WB_OPEN_SIZE},
                {W100_MAKE, SX_WIN_CREATE_ELEMENT, SX_WB_CREATE_SIZE},
                {W100_WAIT, SX_WIN_WAIT_EVENT, SX_WB_WAIT_SIZE},
                {W100_CLOSE, SX_WIN_CLOSE_WINDOW, SX_WB_CLOSE_SIZE}};
    for (size_t i = 0; i < 4; i++)
    {
        uint8_t *block = &bytes[(size_t)HEAD[i].at * 2];
        sx_win_put16(block + SX_WB_FUNCTION, HEAD[i].function);
        sx_win_put16(block + SX_WB_VERSION, SX_WIN_VERSION);
        sx_win_put32(block + SX_WB_SIZE, HEAD[i].size);
    }
    uint8_t *open = &bytes[W100_OPEN * 2];
    sx_win_put16(open + SX_WB_OPEN_W, 200);
    sx_win_put16(open + SX_WB_OPEN_H, 100);
    sx_win_put32(open + SX_WB_OPEN_TITLE, 01000 + W100_TITLE);
    sx_win_put16(open + SX_WB_OPEN_TITLE + 4, 3); /* an odd length */
    uint8_t *make = &bytes[W100_MAKE * 2];
    sx_win_put16(make + SX_WB_CREATE_KIND, SX_WIN_BUTTON);
    sx_win_put16(make + SX_WB_CREATE_X, 10);
    sx_win_put16(make + SX_WB_CREATE_Y, 10);
    sx_win_put32(make + SX_WB_CREATE_TEXT, 01000 + W100_TITLE);
    sx_win_put16(make + SX_WB_CREATE_TEXT + 4, 3);
    uint8_t *wait = &bytes[W100_WAIT * 2];
    sx_win_put32(wait + SX_WB_WAIT_TIMEOUT, timeout);
    sx_win_put32(wait + SX_WB_WAIT_MASK, 1u << SX_WIN_EV_CLICK);
    memcpy(&bytes[W100_TITLE * 2], "N10?", 4);
    for (int i = W100_OPEN; i < W100_PTR; i++)
    {
        program[i] = sx_win_get16(&bytes[(size_t)i * 2]);
    }
    for (int i = 0; i < 4; i++)
    {
        program[W100_PTR + i] = (uint16_t)(01000 + BLOCKS[i]);
    }
    if (bad_block)
    {
        program[W100_PTR] = 0177777;
    }
}

typedef struct
{
    SxRunner *r;
    SxSession *s;
    const char *path;
    char msg[1024];
    int rc;
    SDL_AtomicInt done;
} WinRun;

static int SDLCALL win_run_thread(void *arg)
{
    WinRun *w = arg;
    w->rc = sx_run_program(w->r, w->s, w->path, "", w->msg, sizeof w->msg);
    SDL_SetAtomicInt(&w->done, 1);
    return 0;
}

typedef enum
{
    WIN_CLICK,
    WIN_ABORT,
    WIN_STOP,   /* sx_proc_stop: the desktop stops it */
    WIN_NOTHING /* it must end by itself */
} WinDo;

/* Run one window program in a root of its own; returns the character it printed, 0 none. */
static char run_window_program(const char *dom, const uint16_t *words, WinDo what,
                               const char *title, int *rc)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxwin") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/WIN.BPUN", dir);
    CHECK(words == NULL || write_bpun(path, words, W100_WORDS) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    WinRun run = {.r = r, .s = s, .path = (dom != NULL) ? dom : path};
    SDL_SetAtomicInt(&run.done, 0);
    SDL_Thread *t = SDL_CreateThread(win_run_thread, "window program", &run);
    CHECK(t != NULL);
    SxWinNew n;
    memset(&n, 0, sizeof n);
    for (int i = 0; i < 1000 && SDL_GetAtomicInt(&run.done) == 0 && n.handle == 0; i++)
    {
        if (!sx_win_next_new(procs.w, &n))
        {
            SDL_Delay(5);
        }
    }
    if (title != NULL)
    {
        CHECK(n.handle != 0 && strcmp(n.title, title) == 0 && n.w == 200 && n.h == 100);
    }
    sx_win_set_shown(procs.w, n.handle, 1);
    for (int i = 0; i < 1000 && what != WIN_NOTHING && SDL_GetAtomicInt(&run.done) == 0; i++)
    {
        if (what == WIN_CLICK)
        {
            sx_win_click(procs.w, n.handle, 12, 12, 1, 0); /* no button yet: nothing happens */
        }
        else if (sx_win_count(procs.w) == 2) /* the button is made; its wait is next */
        {
            SDL_Delay(50);
            if (what == WIN_ABORT)
            {
                sx_session_abort(s);
            }
            else
            {
                CHECK(sx_proc_stop(procs.t, 1) == 0);
            }
            what = WIN_NOTHING;
        }
        SDL_Delay(5);
    }
    SDL_WaitThread(t, NULL);
    CHECK(sx_win_count(procs.w) == 0); /* closed by the program or with its record */
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    (void)sx_console_read_grid(c, grid, NULL, NULL);
    if (run.rc != 0)
    {
        printf("run: %s\n", run.msg);
    }
    *rc = run.rc;
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
    return grid[0][0];
}

/* An ND-100 program started from a terminal uses the window call: its window has its title
 * (word addresses, an odd length), it gets the click, its wait can time out and be stopped. */
static void test_nd100_window(void)
{
    static uint16_t program[W100_WORDS];
    int rc = -1;
    window_program(program, 0xFFFFFFFFu, false);
    CHECK(run_window_program(NULL, program, WIN_CLICK, "N10", &rc) == 'K');
    CHECK(rc == 0);
    CHECK(run_window_program(NULL, program, WIN_ABORT, "N10", &rc) != 'K');
    CHECK(rc == -1);
    CHECK(run_window_program(NULL, program, WIN_STOP, "N10", &rc) == 'F');
    CHECK(rc == 0); /* the call gave WOKEN, the program ended by itself */
    window_program(program, 50, false);
    CHECK(run_window_program(NULL, program, WIN_NOTHING, "N10", &rc) == 'F');
    CHECK(rc == 0); /* NO-EVENT */
    window_program(program, 0xFFFFFFFFu, true);
    CHECK(run_window_program(NULL, program, WIN_NOTHING, NULL, &rc) == 'F');
    CHECK(rc == 0); /* BAD-ADDRESS, in A only */
}

/* The same from an ND-500 program (tests/data/WINDOW.s). */
static void test_nd500_window(void)
{
    const char *dom = getenv("SX_TEST_WINDOW_DOM");
    CHECK(dom != NULL && dom[0] != '\0');
    if (dom == NULL || dom[0] == '\0')
    {
        return;
    }
    int rc = -1;
    CHECK(run_window_program(dom, NULL, WIN_CLICK, "N500", &rc) == 'K');
    CHECK(rc == 0);
    CHECK(run_window_program(dom, NULL, WIN_ABORT, "N500", &rc) != 'K');
    CHECK(rc == -1);
    CHECK(run_window_program(dom, NULL, WIN_STOP, "N500", &rc) == 'F');
    CHECK(rc == 0);
}

/* Wait until a console's first row begins with text; says what was there when it does not. */
static bool first_row_is(SxConsole *c, const char *text)
{
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    bool is = false;
    for (int n = 0; n < 500 && !is; n++)
    {
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        is = strncmp(grid[0], text, strlen(text)) == 0;
        if (!is)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    if (!is)
    {
        printf("first row: %.*s\n", SX_CONSOLE_COLS, grid[0]);
    }
    return is;
}

/* ---- several programs at once, each on a machine of its own ---- */

#define MANY_MAX (SX_PLACES_MAX + 2)

/* A system with a terminal for each program. */
typedef struct
{
    char dir[SX_TEMP_DIR_MAX];
    char key[600]; /* asks with ?, reads a byte and prints it: ECHO_PROGRAM, or tests/data/KEY.DOM */
    char path[600]; /* many_bpun's */
    SxKernel *k;
    SxRunner *r;
    Procs procs;
    SxConsole *c[MANY_MAX];
    WinRun run[MANY_MAX];
    SDL_Thread *t[MANY_MAX];
    int count;
    uint32_t started_by_programs; /* runs a program started through 70B (each takes a number) */
} Many;

/* Write an ND-100 program; its path. */
static const char *many_bpun(Many *m, const char *name, const uint16_t *words, size_t n)
{
    (void)snprintf(m->path, sizeof m->path, "%s/SYSTEM/%s", m->dir, name);
    CHECK(write_bpun(m->path, words, (uint16_t)n) == 0);
    return m->path;
}

static void many_up(Many *m, bool nd100)
{
    memset(m, 0, sizeof *m);
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    (void)snprintf(m->key, sizeof m->key, "%s/tests/data/KEY.DOM", src);
    CHECK(sx_temp_dir_make(m->dir, sizeof m->dir, "sxmany") == 0);
    CHECK(write_users(m->dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", m->dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    if (nd100)
    {
        (void)snprintf(m->key, sizeof m->key, "%s", many_bpun(m, "KEY.BPUN", ECHO_PROGRAM,
                                                              SDL_arraysize(ECHO_PROGRAM)));
    }
    m->k = sx_kernel_start();
    CHECK(sx_core_start(m->k, m->dir) == 0);
    char why[512] = "";
    m->r = sx_runner_create(m->k, m->dir, why, sizeof why);
    CHECK(m->r != NULL);
    procs_up(&m->procs, m->r);
}

/* Start a program on a terminal of its own; its number is the index + 1
 * (the caller waits until it runs before it starts the next). */
static int many_start(Many *m, const char *path)
{
    const int i = m->count++;
    m->c[i] = sx_console_create();
    WinRun *w = &m->run[i];
    w->r = m->r;
    w->s = sx_session_create(m->r, m->c[i], "SYSTEM", 0);
    w->path = path;
    SDL_SetAtomicInt(&w->done, 0);
    m->t[i] = SDL_CreateThread(win_run_thread, "program", w);
    CHECK(w->s != NULL && m->t[i] != NULL);
    return i;
}

/* Start a program that asks and reads a byte, and wait until its read is blocked. */
static int many_start_asking(Many *m, const char *path)
{
    const int i = many_start(m, path);
    CHECK(first_row_is(m->c[i], "?"));
    for (int n = 0; n < 1000 && sx_console_key_waits(m->c[i]) == 0; n++)
    {
        SDL_Delay(5);
    }
    CHECK(sx_console_key_waits(m->c[i]) > 0);
    return i;
}

static int many_start_key(Many *m)
{
    return many_start_asking(m, m->key);
}

static bool many_done(Many *m, int i)
{
    for (int n = 0; n < 2000 && SDL_GetAtomicInt(&m->run[i].done) == 0; n++)
    {
        SDL_Delay(5);
    }
    return SDL_GetAtomicInt(&m->run[i].done) != 0;
}

/* Type a byte; the key program must print it and end by itself. */
static void many_key_ends(Many *m, int i, char key)
{
    CHECK(SDL_GetAtomicInt(&m->run[i].done) == 0);
    CHECK(sx_console_put_key(m->c[i], (uint16_t)(unsigned char)key) == 0);
    CHECK(many_done(m, i) && m->run[i].rc == 0);
    const char want[4] = {'?', key, key, '\0'}; /* the terminal's echo, and the program's */
    CHECK(first_row_is(m->c[i], want));
}

static void many_down(Many *m)
{
    for (int i = 0; i < m->count; i++)
    {
        sx_session_abort(m->run[i].s); /* nothing when it has ended */
    }
    for (int i = 0; i < m->count; i++)
    {
        SDL_WaitThread(m->t[i], NULL);
        sx_session_destroy(m->r, m->run[i].s);
        sx_console_destroy(m->c[i]);
    }
    sx_runner_destroy(m->r);
    procs_check_and_free(&m->procs, (uint32_t)m->count + m->started_by_programs);
    CHECK(sx_core_stop(m->k) == 0);
    sx_kernel_stop(m->k);
    remove_tree(m->dir);
}

/* A program that waits for a key and one that waits for a window event, while a third runs to
 * its end and prints row; both go on after it. */
static void two_at_once(Many *m, const char *window_path, const char *third_path, const char *row)
{
    const int key = many_start_key(m);
    const int window = many_start(m, window_path);
    for (int n = 0; n < 1000 && sx_win_count(m->procs.w) < 2; n++)
    {
        SDL_Delay(5);
    }
    CHECK(sx_win_count(m->procs.w) == 2);
    const int third = many_start(m, third_path);
    CHECK(many_done(m, third) && m->run[third].rc == 0);
    CHECK(first_row_is(m->c[third], row));
    char doing[64];
    sx_program_doing(sx_runner_subsystems(m->r), (uint32_t)key + 1, doing, sizeof doing);
    CHECK(strcmp(doing, "reading the keyboard") == 0);
    CHECK(SDL_GetAtomicInt(&m->run[window].done) == 0 && sx_procs_count(m->procs.t) == 2);
    many_key_ends(m, key, 'X');
    CHECK(SDL_GetAtomicInt(&m->run[window].done) == 0 && sx_win_count(m->procs.w) == 2);
}

static void test_nd500_two_at_once(void)
{
    static Many m;
    many_up(&m, false);
    two_at_once(&m, getenv("SX_TEST_WINDOW_DOM"), getenv("SX_TEST_DOM"),
                "START AFTER   2147483647");
    many_down(&m);
}

static void test_nd100_two_at_once(void)
{
    static Many m;
    many_up(&m, true);
    static uint16_t program[W100_WORDS];
    window_program(program, 0xFFFFFFFFu, false);
    char window[600];
    (void)snprintf(window, sizeof window, "%s", many_bpun(&m, "WIN.BPUN", program, W100_WORDS));
    two_at_once(&m, window, many_bpun(&m, "OK.BPUN", PROGRAM, SDL_arraysize(PROGRAM)), "OK");
    many_down(&m);
}

/* Both kinds at the same time. */
static void test_nd100_and_nd500(void)
{
    static Many m;
    many_up(&m, true);
    const int nd100 = many_start_key(&m);
    const int nd500 = many_start(&m, getenv("SX_TEST_DOM"));
    CHECK(many_done(&m, nd500) && m.run[nd500].rc == 0);
    many_key_ends(&m, nd100, 'X');
    many_down(&m);
}

/* The same file three times, each with its own data; one is stopped by its number, the others go
 * on. */
static void same_file(bool nd100)
{
    static Many m;
    many_up(&m, nd100);
    const int first = many_start_key(&m);
    const int second = many_start_key(&m);
    const int stopped = many_start_key(&m);
    CHECK(sx_program_stop(sx_runner_subsystems(m.r), (uint32_t)stopped + 1) == 0);
    CHECK(many_done(&m, stopped) && m.run[stopped].rc == -1);
    CHECK(strcmp(m.run[stopped].msg, "aborted") == 0);
    many_key_ends(&m, second, 'Y');
    many_key_ends(&m, first, 'X');
    many_down(&m);
}

static void test_nd500_same_dom(void)
{
    same_file(false);
}

static void test_nd100_same_file(void)
{
    same_file(true);
}

/* One computes without end: another runs to its end, and the first is stopped. */
static void endless(Many *m, int loop, const char *other_path)
{
    const int other = many_start(m, other_path);
    CHECK(many_done(m, other) && m->run[other].rc == 0);
    CHECK(SDL_GetAtomicInt(&m->run[loop].done) == 0);
    CHECK(sx_program_stop(sx_runner_subsystems(m->r), (uint32_t)loop + 1) == 0);
    CHECK(many_done(m, loop) && strcmp(m->run[loop].msg, "aborted") == 0);
}

static void test_nd500_endless(void)
{
    static Many m;
    many_up(&m, false);
    const int loop = many_start_key(&m);
    CHECK(sx_console_put_key(m.c[loop], 'L') == 0);
    endless(&m, loop, getenv("SX_TEST_DOM"));
    many_down(&m);
}

/* ESCAPE on an ND-500 program that runs outside a monitor call (KEY.DOM's L: a GO to itself)
 * prints SINTRAN's user break with segment and address (PLAN H20 (2), lane 2 probe LOOPY:
 * CR LF, " *** N500 USER BREAK AT:  1        27B ***", CR LF), not "aborted". */
static void test_nd500_user_break_running(void)
{
    static Many m;
    many_up(&m, false);
    const int loop = many_start_key(&m);
    CHECK(sx_console_put_key(m.c[loop], 'L') == 0);
    SDL_Delay(200); /* into the loop; it cannot end by itself */
    CHECK(SDL_GetAtomicInt(&m.run[loop].done) == 0);
    CHECK(sx_console_put_key(m.c[loop], 033) == 0);
    CHECK(many_done(&m, loop));
    const char *msg = m.run[loop].msg;
    printf("user break text: %s\n", msg);
    static const char head[] = "\r\n *** N500 USER BREAK AT:  1";
    static const char tail[] = "B ***\r\n";
    CHECK(strncmp(msg, head, sizeof head - 1) == 0);
    const size_t n = strlen(msg);
    CHECK(n == sizeof head - 1 + 10 + sizeof tail - 1);
    CHECK(strcmp(msg + n - (sizeof tail - 1), tail) == 0);
    bool digits = false;
    for (size_t i = sizeof head - 1; i < sizeof head - 1 + 10; i++)
    {
        const char ch = msg[i];
        CHECK(ch == ' ' ? !digits : (ch >= '0' && ch <= '7'));
        digits = digits || ch != ' ';
    }
    CHECK(digits);
    many_down(&m);
}

/* ESCAPE while an ND-500 program waits in a monitor call (KEY.DOM's MON 1B at its `?`, next
 * instruction 08000031H) prints SINTRAN's user break with the call's return address (PLAN H20,
 * lane 2 IN01: CR LF, " *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  1      4346B ***",
 * CR LF; 4346B was the resume address in the monitor-call log). */
static void test_nd500_user_break_input(void)
{
    static Many m;
    many_up(&m, false);
    const int key = many_start_key(&m);
    CHECK(first_row_is(m.c[key], "?"));
    SDL_Delay(200); /* into the read */
    CHECK(SDL_GetAtomicInt(&m.run[key].done) == 0);
    CHECK(sx_console_put_key(m.c[key], 033) == 0);
    CHECK(many_done(&m, key));
    printf("user break text: %s\n", m.run[key].msg);
    CHECK(strcmp(m.run[key].msg,
                 "\r\n *** N500 USER BREAK WHEN EXECUTING MONITOR CALL AT:  1        61B ***\r\n") == 0);
    many_down(&m);
}

/* A program stopped from outside while it waits in a long 104B ends at once, not when the time is
 * up (PLAN D8: the stop must wake ndmonlib's wait, mon_wait_wake). */
/* A program stopped from outside while it waits ends at once, not when the time is up (PLAN D8:
 * the stop must wake ndmonlib's wait). mon: the program's MON word at 1005B. */
static void stop_in_wait(uint16_t mon)
{
    static Many m;
    uint16_t words[SDL_arraysize(HOLD_PROGRAM)];
    memcpy(words, HOLD_PROGRAM, sizeof words);
    words[5] = mon;
    many_up(&m, true);
    const int hold = many_start(&m, many_bpun(&m, "HOLD.BPUN", words, SDL_arraysize(words)));
    CHECK(first_row_is(m.c[hold], "?"));
    SDL_Delay(200); /* into the wait; the program cannot end by itself for 60 s */
    CHECK(SDL_GetAtomicInt(&m.run[hold].done) == 0);
    const Uint64 t0 = SDL_GetTicks();
    CHECK(sx_program_stop(sx_runner_subsystems(m.r), (uint32_t)hold + 1) == 0);
    CHECK(many_done(&m, hold) && strcmp(m.run[hold].msg, "aborted") == 0);
    CHECK(SDL_GetTicks() - t0 < 2000);
    many_down(&m);
}

/* 104B: a key typed ends its wait, so it waits in the console (ConsoleIO.wait_for_input_until). */
static void test_nd100_stop_in_hold(void)
{
    stop_in_wait(0153104);
}

/* 267B: a wait for time only (ndmonlib mon_wait_time). */
static void test_nd100_stop_in_timeout(void)
{
    stop_in_wait(0153267);
}

static void test_nd100_endless(void)
{
    static Many m;
    many_up(&m, true);
    const int loop = many_start(
        &m, many_bpun(&m, "LOOP.BPUN", LOOP_PROGRAM, SDL_arraysize(LOOP_PROGRAM)));
    CHECK(first_row_is(m.c[loop], "?"));
    endless(&m, loop, many_bpun(&m, "OK.BPUN", PROGRAM, SDL_arraysize(PROGRAM)));
    many_down(&m);
}

/* A fault ends its own program, with its text and its dump; the other goes on. dump: a text the
 * message must hold, or NULL: no dump line in the text (ND-100 and ND-500: the user sees no dump,
 * as on SINTRAN III; its name goes to the host log; BUGS S75, PLAN B8); file: the dump file in
 * SYSTEM's folder of the dump folder beside the root. */
static void fault(Many *m, const char *path, const char *text, const char *dump, const char *file)
{
    const int bad = many_start_asking(m, path);
    const int good = many_start_key(m);
    CHECK(sx_console_put_key(m->c[bad], 'F') == 0);
    CHECK(many_done(m, bad) && m->run[bad].rc == -1);
    printf("fault text: %s\n", m->run[bad].msg);
    CHECK(strncmp(m->run[bad].msg, text, strlen(text)) == 0);
    CHECK((dump != NULL) ? strstr(m->run[bad].msg, dump) != NULL
                         : strstr(m->run[bad].msg, "dump") == NULL);
    char where[600];
    struct stat st;
    (void)snprintf(where, sizeof where, "%s/SYSTEM/%s", m->dir, file);
    CHECK(stat(where, &st) != 0); /* not in the user's area (owner 2026-12-11, PLAN B7) */
    (void)snprintf(where, sizeof where, "%s-DUMPS/SYSTEM/%s", m->dir, file);
    CHECK(stat(where, &st) == 0); /* ndmonlib 590a44b: <root>-DUMPS/<USER>/NAME-nnn.DUMP */
    many_key_ends(m, good, 'X');
}

static void test_nd500_fault(void)
{
    static Many m;
    many_up(&m, false);
    fault(&m, m.key, "[STOP] ", NULL, "KEY-001.DUMP");
    many_down(&m);
}

static char *screen_text(SxConsole *c, char *buf, size_t size);
static void shell_line(SxConsole *c, SxSession *s, const char *line);

/* Gives 70B with A the address of the text after it (two bytes a word, high byte first, ending
 * at the apostrophe: ndmonlib mon_70B_CallCommand.c), then leaves. Loaded at 1000B. */
static const uint16_t CALLER_PROGRAM[] = {
    0044003,              /* 1000 LDA *+3    A = 1004B, the text */
    0153070,              /* 1001 MON 70     CallCommand; back at P+1 when it starts nothing */
    0153000,              /* 1002 MON 0      leave */
    0001004,              /* 1003 the text's address */
    ('O' << 8) | 'K',     /* 1004 "OK'" */
    ('\'' << 8),          /* 1005 */
};

static const uint16_t CALLER_NONE_PROGRAM[] = {
    0044003,              /* 1000 LDA *+3 */
    0153070,              /* 1001 MON 70 */
    0153000,              /* 1002 MON 0 */
    0001004,              /* 1003 */
    ('N' << 8) | 'O',     /* 1004 "NONE'" */
    ('N' << 8) | 'E',     /* 1005 */
    ('\'' << 8),          /* 1006 */
};

/* A program that names another through 70B ends, and the other then runs on the same terminal
 * (ndmonlib mon_command_line_nd100: the frontend's starter; the caller does not come back). A
 * name no file has: "NONE" and NO SUCH FILE NAME, and the caller goes on (lane 2, MONPU 01). */
static void test_nd100_70b_starts_program(void)
{
    static Many m;
    many_up(&m, true);
    (void)many_bpun(&m, "OK.BPUN", PROGRAM, SDL_arraysize(PROGRAM));
    char caller[600];
    (void)snprintf(caller, sizeof caller, "%s",
                   many_bpun(&m, "CALLER.BPUN", CALLER_PROGRAM, SDL_arraysize(CALLER_PROGRAM)));
    const int i = many_start(&m, caller);
    CHECK(many_done(&m, i) && m.run[i].rc == 0);
    CHECK(first_row_is(m.c[i], "OK"));
    char none[600];
    (void)snprintf(none, sizeof none, "%s",
                   many_bpun(&m, "CALNONE.BPUN", CALLER_NONE_PROGRAM,
                             SDL_arraysize(CALLER_NONE_PROGRAM)));
    const int j = many_start(&m, none);
    CHECK(many_done(&m, j) && m.run[j].rc == 0);
    char text[4096];
    CHECK(strstr(screen_text(m.c[j], text, sizeof text), "NO SUCH FILE NAME") != NULL);
    m.started_by_programs = 1u; /* OK, started by CALLER */
    many_down(&m);
}

/* On the kernel thread: the session's end, as a TAD link's end makes it (tad.c
 * MON_TAD_EV_DISCONNECTED) before a program typed on that link is loaded. */
static int end_session_call(void *arg)
{
    mon_session_end((MonSession *)arg);
    return 0;
}

/* On the kernel thread: 1 when file 100B (the terminal's scratch file) is open in the session. */
static int scratch_open_call(void *arg)
{
    MonSession *before = mon_session_serve((MonSession *)arg);
    const OpenFileEntry *e = mon_file_table_get(64);
    const int open = (e != NULL && e->in_use) ? 1 : 0;
    (void)mon_session_serve(before);
    return open;
}

/* A program started for a session that has ended is refused by name and opens nothing: the
 * session's files were given back at its end, so a scratch file opened by the load would stay
 * open for ever (unit tad tad_link_end_at_program_start left SCRATCH03.DATA open; on Windows its
 * temporary folder could not be removed). */
static void test_nd100_ended_session_not_loaded(void)
{
    static Many m;
    many_up(&m, true);
    char path[600];
    (void)snprintf(path, sizeof path, "%s",
                   many_bpun(&m, "OK.BPUN", PROGRAM, SDL_arraysize(PROGRAM)));
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    MonSession *mon = sx_session_mon(s);
    CHECK(sx_kernel_call(m.k, end_session_call, mon, NULL) == 0);
    int open = -1;
    CHECK(sx_kernel_call(m.k, scratch_open_call, mon, &open) == 0 && open == 0);
    char msg[512] = "";
    CHECK(sx_run_program(m.r, s, path, "", msg, sizeof msg) != 0);
    CHECK(strstr(msg, "session ended") != NULL);
    open = -1;
    CHECK(sx_kernel_call(m.k, scratch_open_call, mon, &open) == 0 && open == 0);
    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    m.started_by_programs = 1u; /* the refused start took a number */
    many_down(&m);
}

/* Turns ESCAPE off on its own terminal, then waits for a key, then leaves. */
static const uint16_t ESCAPE_OFF_WAIT[] = {
    0171001, /* SAT 1      device 1: the terminal */
    0153071, /* MON 71B    DESCF: ESCAPE off */
    0171001, /* SAT 1 */
    0153001, /* MON 1      INBT: waits for a key */
    0153000, /* MON 0      leave */
};

typedef struct
{
    uint16_t terminal;
    MonSession *mon;   /* the session asked about */
    int records;       /* sessions on SINTRAN's list with that terminal number */
    MonSession *first; /* the first of them: the one a look-up by number finds */
    int escape_on;     /* ESCAPE on for mon: tells when 71B has run */
} TerminalLook;

/* On the kernel thread: who holds the terminal number, and whether ESCAPE is on for t->mon. */
static int terminal_look_call(void *arg)
{
    TerminalLook *t = arg;
    t->records = 0;
    t->first = NULL;
    for (MonSession *m = mon_system()->sessions; m != NULL; m = m->next)
    {
        if (m->terminal_no == t->terminal)
        {
            t->first = (t->records == 0) ? m : t->first;
            t->records++;
        }
    }
    MonSession *before = mon_session_serve(t->mon);
    t->escape_on = mon_get_escape_enabled(1) ? 1 : 0;
    (void)mon_session_serve(before);
    return 0;
}

/* A terminal window closed while its program waits for a key, after the program turned ESCAPE off
 * (71B): the window's end stops the program (sx_session_abort, as app/main.c's close does) and ends
 * its session (sx_session_destroy). A new window on the same terminal number must then be the only
 * record with that number: the old record must not be left on SINTRAN's list for a look-up by
 * number to find (MON lane low, NOTIS DRAW0-B04: ESC was dead in the next window). What the new
 * window's ESCAPE is, is not checked here: 71B sets 5IESC in the terminal's device record, kept by
 * terminal number (ndmonlib mon_terminal_state.c record_of), so it outlives the session; whether
 * SINTRAN III clears it when the line drops is a lane-2 question, not measured. */
static void test_closed_window_leaves_no_record(void)
{
    static Many m;
    many_up(&m, true);
    char path[600];
    (void)snprintf(path, sizeof path, "%s",
                   many_bpun(&m, "ESCW.BPUN", ESCAPE_OFF_WAIT, SDL_arraysize(ESCAPE_OFF_WAIT)));
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    TerminalLook look = {.terminal = sx_session_mon(s)->terminal_no, .mon = sx_session_mon(s)};
    WinRun run = {.r = m.r, .s = s, .path = path};
    SDL_SetAtomicInt(&run.done, 0);
    SDL_Thread *t = SDL_CreateThread(win_run_thread, "escape off", &run);
    CHECK(t != NULL);
    look.escape_on = 1;
    for (int i = 0; i < 2000 && look.escape_on == 1; i++)
    {
        SDL_Delay(5);
        CHECK(sx_kernel_call(m.k, terminal_look_call, &look, NULL) == 0);
    }
    CHECK(look.escape_on == 0); /* 71B has run; the program now waits in 1B */
    SDL_Delay(100);
    CHECK(SDL_GetAtomicInt(&run.done) == 0);
    sx_session_abort(s); /* the window is closed */
    for (int i = 0; i < 1000 && SDL_GetAtomicInt(&run.done) == 0; i++)
    {
        SDL_Delay(5);
    }
    const bool ended = SDL_GetAtomicInt(&run.done) != 0;
    CHECK(ended); /* the waiting program ends when its window closes */
    if (!ended)
    {
        sx_console_put_key(c, 'X'); /* lets the test end */
    }
    SDL_WaitThread(t, NULL);
    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    SxConsole *c2 = sx_console_create();
    SxSession *s2 = sx_session_create(m.r, c2, "SYSTEM", 0);
    CHECK(s2 != NULL);
    CHECK(sx_session_mon(s2)->terminal_no == look.terminal); /* the same number is given again */
    look.mon = sx_session_mon(s2);
    CHECK(sx_kernel_call(m.k, terminal_look_call, &look, NULL) == 0);
    CHECK(look.records == 1);
    CHECK(look.first == sx_session_mon(s2));
    sx_session_destroy(m.r, s2);
    sx_console_destroy(c2);
    m.started_by_programs = 1u;
    many_down(&m);
}

typedef struct
{
    MonSession *mon;
    const char *path;
    int rc;
} ExecJob;

/* On the kernel thread, the session served, as ndmonlib's mon_317B_ExecuteCommand calls it: the
 * session's own 317B starter with a program ndmonlib has found. */
static int exec_hook_call(void *arg)
{
    ExecJob *j = arg;
    MonSession *before = mon_session_serve(j->mon);
    MonSessionHooks h;
    mon_session_hooks_of(j->mon, &h);
    j->rc = (h.execute_command != NULL) ? h.execute_command(h.host, NULL, NULL, j->path, "") : -9;
    (void)mon_session_serve(before);
    return 0;
}

/* 317B from an ND-500 program with a line that names a program (nd-lang
 * docs/measurements/moncall-317b-2026-11-30.md: the caller does not come back, the program runs):
 * the session's starter notes it and sx_run_program runs it after the caller, on the same terminal.
 * Here the caller is OK.BPUN (prints OK) and the program started is OK.BPUN again: OKOK. Before
 * the session had a 317B starter, ndmonlib stopped the caller with "no program starter in this
 * frontend" (NC-A06 starting CAT-CAT5-B). */
static void test_317b_starts_program(void)
{
    static Many m;
    many_up(&m, true);
    char path[600];
    (void)snprintf(path, sizeof path, "%s",
                   many_bpun(&m, "OK.BPUN", PROGRAM, SDL_arraysize(PROGRAM)));
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ExecJob j = {.mon = sx_session_mon(s), .path = path, .rc = -1};
    CHECK(sx_kernel_call(m.k, exec_hook_call, &j, NULL) == 0);
    CHECK(j.rc == 0);
    char msg[512] = "";
    CHECK(sx_run_program(m.r, s, path, "", msg, sizeof msg) == 0);
    CHECK(first_row_is(c, "OKOK"));
    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    m.started_by_programs = 2u; /* the caller and the program it started */
    many_down(&m);
}

/* ---- 60B's ND-500 domain host (subsys/nd500/nd500_domain.c) ---- */

/* One old-format domain in SYSTEM's DESCRIPTION-FILE:DESC, laid out as nd500x's test/test_run_many.c
 * make_domains writes one: its program is MON 0B alone. STADR, THA and the trap enable word are
 * those of LINKAGE-LOAD-H02 in the NLL DESC (nd500x ndlib_dom.c: ENABLEINT 0FFE00AC gives OTE1
 * FC015800 and OTE2 0000001F), except STADR and THA, which point into this small domain. */
#define DOMT_STADR  0x08000000u
#define DOMT_THA    0x08000100u
#define DOMT_ENABLE 0x0FFE00ACu

static void domt_put16(uint8_t *b, uint32_t at, uint16_t v)
{
    b[at] = (uint8_t)(v >> 8);
    b[at + 1] = (uint8_t)v;
}

static void domt_put32(uint8_t *b, uint32_t at, uint32_t v)
{
    domt_put16(b, at, (uint16_t)(v >> 16));
    domt_put16(b, at + 2, (uint16_t)v);
}

/* domt_write into the folder of any user. */
static int domt_write_user(const char *dir, const char *user, const char *file, const void *p,
                           size_t n)
{
    char path[700];
    (void)snprintf(path, sizeof path, "%s/%s/%s", dir, user, file);
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    const size_t put = fwrite(p, 1, n, f);
    return (fclose(f) == 0 && put == n) ? 0 : -1;
}

/* A domain of one program and one data segment in user's folder: NAME:PSEG, NAME:DSEG and
 * DESCRIPTION-FILE:DESC with the one entry NAME (tname: the name with its ' ), THA tha. */
static int domt_make_named(const char *dir, const char *user, const char *tname, uint32_t tha)
{
    static uint8_t desc[0x5000];
    uint8_t code[0x200] = {0xC3, 0xF8, 0x00, 0x00, 0x00, 0x00}; /* MON 0B */
    uint8_t data[0x1000] = {0};
    memset(desc, 0, sizeof desc);
    const uint32_t at = 0x4000u; /* the segment entry */
    const uint32_t pos = 256u;   /* the domain entry */
    const size_t tl = strlen(tname);
    memcpy(&desc[at + 4], tname, tl);
    domt_put16(desc, at + 58, 0xD804);
    domt_put16(desc, at + 86, (uint16_t)((1 << 11) | (1 << 6)));
    domt_put32(desc, at + 92, sizeof code - 1u);
    domt_put32(desc, at + 100, sizeof data - 1u);
    domt_put32(desc, pos + 0, at);
    memcpy(&desc[pos + 4], tname, tl);
    domt_put16(desc, pos + 28, 1u << 14);
    domt_put32(desc, pos + 30, DOMT_STADR);
    domt_put32(desc, pos + 34, DOMT_ENABLE);
    domt_put32(desc, pos + 38, tha);
    domt_put32(desc, pos + 48, 0x02);
    domt_put32(desc, pos + 52, 0x02);
    char pseg[64];
    char dseg[64];
    (void)snprintf(pseg, sizeof pseg, "%.*s.PSEG", (int)(tl - 1u), tname);
    (void)snprintf(dseg, sizeof dseg, "%.*s.DSEG", (int)(tl - 1u), tname);
    if (domt_write_user(dir, user, pseg, code, sizeof code) != 0 ||
        domt_write_user(dir, user, dseg, data, sizeof data) != 0)
    {
        return -1;
    }
    return domt_write_user(dir, user, "DESCRIPTION-FILE.DESC", desc, sizeof desc);
}

/* SYSTEM: ONE:PSEG, ONE:DSEG and DESCRIPTION-FILE:DESC with the entry ONE. */
static int domt_make(const char *dir)
{
    return domt_make_named(dir, "SYSTEM", "ONE'", DOMT_THA);
}

typedef struct
{
    MonSession *mon;
    const char *name;
    uint32_t regs[MON_ND500_REGS];
    MonNd500DomainState state;
    MonNd500DomainEnd how;
    MonCallWait wait;
    int rc;
    const MonNd500StandardDomain *std; /* NULL: a DESCRIPTION-FILE entry or a :DOM */
    char why[512];
} DomJob;

/* The domain information the host keeps for the domain placed for j's session: owner and
 * old_format are what ndmonlib counts the domain's files through (215B, 421B). */
static int dom_info_is(DomJob *j, const char *owner, int old_format)
{
    MonDomainInfo info;
    if (sx_nd500_domain_info(j->mon, &info) != 0)
    {
        printf("no domain information for %s\n", j->name);
        return 0;
    }
    if (strcmp(info.owner, owner) != 0 || info.old_format != old_format)
    {
        printf("%s: owner %s old_format %d, want %s %d\n", j->name, info.owner, info.old_format,
               owner, old_format);
        return 0;
    }
    return 1;
}

/* On the kernel thread, the session served, as ndmonlib's 60B calls them. */
static int dom_place_call(void *arg)
{
    DomJob *j = arg;
    const MonNd500DomainHost *h = mon_host_services()->nd500_domain;
    MonSession *before = mon_session_serve(j->mon);
    j->why[0] = '\0';
    j->rc = (h != NULL) ? h->place(h->ctx, j->mon, j->name, DOMT_STADR, j->std, j->regs, j->why,
                                   sizeof j->why)
                        : -9;
    (void)mon_session_serve(before);
    return 0;
}

static int dom_run_call(void *arg)
{
    DomJob *j = arg;
    const MonNd500DomainHost *h = mon_host_services()->nd500_domain;
    MonSession *before = mon_session_serve(j->mon);
    j->rc = (h != NULL) ? h->run(h->ctx, j->mon, j->regs, j->why, sizeof j->why) : -9;
    (void)mon_session_serve(before);
    return 0;
}

static int dom_poll_call(void *arg)
{
    DomJob *j = arg;
    const MonNd500DomainHost *h = mon_host_services()->nd500_domain;
    MonSession *before = mon_session_serve(j->mon);
    memset(&j->wait, 0, sizeof j->wait);
    j->state = (h != NULL)
                   ? h->poll(h->ctx, j->mon, j->regs, &j->how, &j->wait, j->why, sizeof j->why)
                   : MON_ND500_DOMAIN_FAILED;
    (void)mon_session_serve(before);
    return 0;
}

/* The register block place gives is the one lane 2's 10B read after 56B for ND FORTRAN-500-K02 and
 * ND COBOL (the ND-500 lane, nd-lang docs/measurements/nd500-registers-2026-12-23.md section 15): P
 * and THA of the domain, OTE from its trap enable word, TEMM1 FFFFFA00, TEMM2 1F, PS 4C48000A at the
 * first place and 3 more at each place after it (1 more after a place that failed), all else 0. Then
 * run and poll: the domain's MON 0B ends it as its own end. */

/* BUGS S125: a domain named with a directory and no :DOM, "ND (DOMAIN-USER)FORTRAN-500-K02", is
 * placed from the entry of that name in the named user's DESCRIPTION-FILE. Lane 2 boot 17 (nd-lang
 * docs/measurements/nd500-s125-domain-place-2026-12-25.md sections 7 and 7a): with no :DOM, the open of
 * (DOMAIN-USER)FORTRAN-500-K02:DOM failed with 56B and (DOMAIN-USER)DESCRIPTION-FILE:DESC was opened and
 * read before the place (names measured in boot 22). A
 * user with no DESCRIPTION-FILE (then SYSTEM's, by the carve) is not measured: it stops by name. */
static void test_nd500_domain_file_form_desc(void)
{
    static Many m;
    many_up(&m, false);
    CHECK(domt_make(m.dir) == 0);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    static DomJob j;
    memset(&j, 0, sizeof j);
    j.mon = sx_session_mon(s);

    /* (SYSTEM)ONE, no ONE:DOM: SYSTEM's entry ONE, the registers the bare name gives */
    j.name = "(SYSTEM)ONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    if (j.rc != 0)
    {
        printf("place (SYSTEM)ONE: %s\n", j.why);
    }
    CHECK(j.rc == 0 && j.regs[0] == DOMT_STADR && j.regs[22] == DOMT_THA);
    CHECK(j.regs[29] == 0xFC015800u && j.regs[30] == 0x0000001Fu);
    /* An entry of a DESCRIPTION-FILE: old format, owned by that file's directory */
    CHECK(dom_info_is(&j, "SYSTEM", 1));

    /* GUEST has no DESCRIPTION-FILE yet: not measured, stops by name */
    char udir[700];
    (void)snprintf(udir, sizeof udir, "%s/GUEST", m.dir);
    CHECK(sx_mkdir(udir, 0755) == 0);
    j.name = "(GUEST)TWO";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == -1 && strstr(j.why, "(GUEST)TWO") != NULL &&
          strstr(j.why, "not measured") != NULL);

    /* The named user's DESCRIPTION-FILE is the one read, not the caller's: another THA there */
    CHECK(domt_make_named(m.dir, "GUEST", "TWO'", DOMT_THA + 0x100u) == 0);
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    if (j.rc != 0)
    {
        printf("place (GUEST)TWO: %s\n", j.why);
    }
    CHECK(j.rc == 0 && j.regs[22] == DOMT_THA + 0x100u);
    /* GUEST's entry, placed by a SYSTEM session: owned by GUEST, whose DESCRIPTION-FILE holds it
     * (it was "SYSTEM", the logged-in user, before: MON lane high's 215B stop, test 93 on m16) */
    CHECK(dom_info_is(&j, "GUEST", 1));

    /* Both a TWO:DOM and the entry TWO: the :DOM is placed (lane 2 boot 27, section 7b: with
     * FORTRAN-500-K02:DOM a copy of PHELLO:DOM beside the entry, the :DOM ran) */
    static uint8_t key[1u << 20];
    FILE *kf = fopen(m.key, "rb");
    CHECK(kf != NULL);
    const size_t kn = (kf != NULL) ? fread(key, 1, sizeof key, kf) : 0;
    if (kf != NULL)
    {
        (void)fclose(kf);
    }
    CHECK(kn > 0xE4u && domt_write_user(m.dir, "GUEST", "TWO.DOM", key, kn) == 0);
    const uint32_t key_tha = ((uint32_t)key[0xE0] << 24) | ((uint32_t)key[0xE1] << 16) |
                             ((uint32_t)key[0xE2] << 8) | key[0xE3];
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    if (j.rc != 0)
    {
        printf("place (GUEST)TWO with a :DOM: %s\n", j.why);
    }
    CHECK(j.rc == 0 && j.regs[22] == key_tha && key_tha != DOMT_THA + 0x100u);
    /* A :DOM: new format, owned by the :DOM's directory (it was old format, owner SYSTEM, before) */
    CHECK(dom_info_is(&j, "GUEST", 0));

    /* Neither a :DOM nor an entry: stops by name */
    j.name = "(SYSTEM)NONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == -1 && strstr(j.why, "(SYSTEM)NONE") != NULL);

    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    many_down(&m);
}

static void test_nd500_domain_host(void)
{
    static Many m;
    many_up(&m, false);
    CHECK(domt_make(m.dir) == 0);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    static DomJob j;
    memset(&j, 0, sizeof j);
    j.mon = sx_session_mon(s);
    j.name = "ONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == 0);
    if (j.rc != 0)
    {
        printf("place: %s\n", j.why);
    }
    CHECK(j.regs[0] == DOMT_STADR);
    CHECK(j.regs[22] == DOMT_THA);
    CHECK(j.regs[29] == 0xFC015800u && j.regs[30] == 0x0000001Fu);
    CHECK(j.regs[35] == 0xFFFFFA00u && j.regs[36] == 0x0000001Fu);
    CHECK(j.regs[18] == 0x4C48000Au);
    int others = 0;
    for (unsigned n = 0; n < MON_ND500_REGS; n++)
    {
        if (n != 0 && n != 18 && n != 22 && n != 29 && n != 30 && n != 35 && n != 36 &&
            j.regs[n] != 0)
        {
            others++;
        }
    }
    CHECK(others == 0);

    j.name = "NONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == -1 && strstr(j.why, "NONE") != NULL);

    j.name = "ONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    /* 0A for the first, +3 for it, +0 for the failed NONE (the ND-500 lane on lane 2, ~/n500-lane
     * ps1-11, ps2-19, ps3-15: a failed place leaves PS as it was) */
    CHECK(j.rc == 0 && j.regs[18] == 0x4C48000Du);

    CHECK(sx_kernel_call(m.k, dom_run_call, &j, NULL) == 0);
    CHECK(j.rc == 0);
    j.state = MON_ND500_DOMAIN_RUNNING;
    for (int i = 0; i < 200 && j.state == MON_ND500_DOMAIN_RUNNING; i++)
    {
        CHECK(sx_kernel_call(m.k, dom_poll_call, &j, NULL) == 0);
        if (j.state == MON_ND500_DOMAIN_RUNNING)
        {
            CHECK(j.wait.wait != NULL);
            (void)j.wait.wait(j.wait.context, j.wait.ticket, 50);
        }
    }
    CHECK(j.state == MON_ND500_DOMAIN_STOPPED && j.how == MON_ND500_END_PROGRAM);

    /* The file form ndmonlib's 10B gives after 130B found a standard domain (ndmonlib 9b6d685,
     * "(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00"): here "(SYSTEM)KEYD", a copy of tests/data/KEY.DOM.
     * P and THA are the :DOM header's (bytes D8 and E0, big-endian). */
    char dom[700];
    (void)snprintf(dom, sizeof dom, "%s/SYSTEM/KEYD.DOM", m.dir);
    FILE *in = fopen(m.key, "rb");
    FILE *out = fopen(dom, "wb");
    CHECK(in != NULL && out != NULL);
    uint8_t hdr[0x100] = {0};
    if (in != NULL && out != NULL)
    {
        uint8_t buf[4096];
        size_t n;
        size_t total = 0;
        while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        {
            if (total == 0)
            {
                memcpy(hdr, buf, (n < sizeof hdr) ? n : sizeof hdr);
            }
            total += fwrite(buf, 1, n, out);
        }
    }
    if (in != NULL)
    {
        (void)fclose(in);
    }
    if (out != NULL)
    {
        CHECK(fclose(out) == 0);
    }
    j.name = "(SYSTEM)KEYD";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == 0);
    if (j.rc != 0)
    {
        printf("place (SYSTEM)KEYD: %s\n", j.why);
    }
    const uint32_t p = ((uint32_t)hdr[0xD8] << 24) | ((uint32_t)hdr[0xD9] << 16) |
                       ((uint32_t)hdr[0xDA] << 8) | hdr[0xDB];
    const uint32_t tha = ((uint32_t)hdr[0xE0] << 24) | ((uint32_t)hdr[0xE1] << 16) |
                         ((uint32_t)hdr[0xE2] << 8) | hdr[0xE3];
    CHECK(j.regs[0] == p && j.regs[22] == tha);
    /* A standard domain of one :PSEG and :DSEG pair (60B 127B): placed at segment P >> 27 with P and THA
     * from the record, OTE 0, TEMM1 FFFFFA00, TEMM2 1F and every other register 0, as lane 2 showed at
     * Ada's, COBOL's and FORTRAN's 12B (nd-lang nd500-registers-2026-12-23.md sections 16, 19). The DESC
     * entry's interrupt word (OTE FC015800 1F above) is not used: the record has none. */
    static const MonNd500StandardDomain PAIR = {"ONEP",     "(SYSTEM)ONE:PSEG", "(SYSTEM)ONE:DSEG",
                                                DOMT_STADR, DOMT_THA,           NULL};
    j.std = &PAIR;
    j.name = "(SYSTEM)ONE";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    if (j.rc != 0)
    {
        printf("place the pair: %s\n", j.why);
    }
    CHECK(j.rc == 0 && j.regs[0] == DOMT_STADR && j.regs[22] == DOMT_THA);
    CHECK(j.regs[29] == 0 && j.regs[30] == 0 && j.regs[35] == 0xFFFFFA00u && j.regs[36] == 0x1Fu);
    int pair_others = 0;
    for (unsigned n = 0u; n < MON_ND500_REGS; n++)
    {
        if (n != 0 && n != 18 && n != 22 && n != 35 && n != 36 && j.regs[n] != 0)
        {
            pair_others++;
        }
    }
    CHECK(pair_others == 0);
    /* A standard domain that is one :DOM file (60B 161B, ndmonlib 0dcfe8c: dom set, pseg and dseg NULL):
     * placed from that file. PLANC-500 G00 on lane 2: P and THA at the 12B are the record's (section 19). */
    const MonNd500StandardDomain DOMSTD = {"KEYS", NULL, NULL, p, tha, "(SYSTEM)KEYD:DOM"};
    j.std = &DOMSTD;
    j.name = "(SYSTEM)KEYD";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    if (j.rc != 0)
    {
        printf("place the :DOM standard domain: %s\n", j.why);
    }
    CHECK(j.rc == 0 && j.regs[0] == p && j.regs[22] == tha);
    /* A standard domain staged from its :DOM: new format, owned by the :DOM's directory */
    CHECK(dom_info_is(&j, "SYSTEM", 0));
    /* A record whose P is not the file's: which one SINTRAN takes is not measured, so it stops by name. */
    const MonNd500StandardDomain DOMBAD = {"KEYS", NULL, NULL, p + 4u, tha, "(SYSTEM)KEYD:DOM"};
    j.std = &DOMBAD;
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == -1 && strstr(j.why, "KEYD") != NULL);
    /* Ada's files are not in this root: it stops by name, the file name only (BUGS S76). */
    static const MonNd500StandardDomain ADA = {"ADA",
                                               "(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00:PSEG",
                                               "(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00:DSEG",
                                               0x08003F69u,
                                               0x0804224Eu,
                                               NULL};
    j.std = &ADA;
    j.name = "(PACK-ONE:ADA-COMMON)ADA-COMPILER-A00";
    CHECK(sx_kernel_call(m.k, dom_place_call, &j, NULL) == 0);
    CHECK(j.rc == -1 && strstr(j.why, "ADA-COMPILER-A00") != NULL && strstr(j.why, "/") == NULL);
    if (j.rc != -1 || strstr(j.why, "/") != NULL)
    {
        printf("place ADA: rc %d, %s\n", j.rc, j.why);
    }
    j.std = NULL;
    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    many_down(&m);
}

typedef struct
{
    MonSession *mon;
    const char *line;
    int rc;
} CallJob;

/* On the kernel thread, the session served, as ndmonlib's mon_70B_CallCommand calls it: the
 * session's own 70B runner with the command text. -9: the session has no runner. */
static int call_hook_call(void *arg)
{
    CallJob *j = arg;
    MonSession *before = mon_session_serve(j->mon);
    MonSessionHooks h;
    mon_session_hooks_of(j->mon, &h);
    char why[120] = "";
    j->rc = (h.call_command != NULL) ? h.call_command(h.host, NULL, NULL, j->line, why, sizeof why)
                                     : -9;
    (void)mon_session_serve(before);
    return 0;
}

/* 70B from an ND-500 program: the session has a runner, and it is ndmonlib's mon_command_run
 * (no second command processor). A name that is no command comes back as MON_COMMAND_NO_SUCH,
 * which 70B turns into 174B as measured (ndmonlib mon_70B_CallCommand.c). Before the session had
 * a runner, ndmonlib stopped the caller with "no command runner in this frontend"
 * (LINKAGE-LOAD-H02 with SET-FI-ACC, application lane, 2026-12-22). */
static void test_70b_has_command_runner(void)
{
    static Many m;
    many_up(&m, true);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(m.r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    CallJob j = {.mon = sx_session_mon(s), .line = "XYZZY-NO-COMMAND", .rc = -1};
    CHECK(sx_kernel_call(m.k, call_hook_call, &j, NULL) == 0);
    CHECK(j.rc == MON_COMMAND_NO_SUCH);
    sx_session_destroy(m.r, s);
    sx_console_destroy(c);
    many_down(&m);
}

static void test_nd100_fault(void)
{
    static Many m;
    many_up(&m, true);
    fault(&m, many_bpun(&m, "FAULT.BPUN", FAULT_PROGRAM, SDL_arraysize(FAULT_PROGRAM)),
          "\n  ERROR 24 AT   1010; ILLEGAL INSTRUCTION\n\n", NULL, "FAULT-001.DUMP");
    many_down(&m);
}

/* Two window programs at once: both windows are open, then each gets its own click and ends. */
static void test_nd100_two_windows(void)
{
    static Many m;
    many_up(&m, true);
    static uint16_t program[W100_WORDS];
    window_program(program, 0xFFFFFFFFu, false);
    (void)many_bpun(&m, "WIN.BPUN", program, W100_WORDS);
    SxWinNew win[2];
    memset(win, 0, sizeof win);
    for (int i = 0; i < 2; i++)
    {
        (void)many_start(&m, m.path);
        for (int n = 0; n < 1000 && win[i].handle == 0; n++)
        {
            if (!sx_win_next_new(m.procs.w, &win[i]))
            {
                SDL_Delay(5);
            }
        }
        CHECK(win[i].handle != 0 && strcmp(win[i].title, "N10") == 0);
        sx_win_set_shown(m.procs.w, win[i].handle, i + 1);
    }
    for (int n = 0; n < 1000 && sx_win_count(m.procs.w) < 4; n++)
    {
        SDL_Delay(5);
    }
    CHECK(sx_win_count(m.procs.w) == 4); /* two windows, each with its button */
    for (int i = 1; i >= 0; i--)
    {
        sx_win_click(m.procs.w, win[i].handle, 12, 12, 1, 0);
        CHECK(many_done(&m, i) && m.run[i].rc == 0);
        CHECK(first_row_is(m.c[i], "K"));
        CHECK(SDL_GetAtomicInt(&m.run[0].done) == (i == 0 ? 1 : 0));
    }
    many_down(&m);
}

/* Every machine in use: the next program is a record that waits, says so, and can be stopped by
 * its number; another gets its machine when one ends. */
static void limit(bool nd100)
{
    static Many m;
    many_up(&m, nd100);
    SxSubsystems *ss = sx_runner_subsystems(m.r);
    const int places = (int)sx_subsystems_for(ss, m.key, NULL)->places;
    for (int i = 0; i < places; i++)
    {
        (void)many_start_key(&m);
    }
    CHECK(sx_procs_count(m.procs.t) == (size_t)places);
    char told[96];
    (void)snprintf(told, sizeof told,
                   "KEY.%s: waiting for an ND-%s machine; all %d are in use ",
                   nd100 ? "BPUN" : "DOM", nd100 ? "100" : "500", places);
    for (int i = 0; i < 2; i++)
    {
        const int waits = many_start(&m, m.key);
        CHECK(first_row_is(m.c[waits], told));
        SxProcInfo info;
        CHECK(sx_proc_info(m.procs.t, (uint32_t)waits + 1, &info) == 0);
        CHECK(info.state == SX_PROC_WAITING);
        char doing[64];
        sx_program_doing(ss, (uint32_t)waits + 1, doing, sizeof doing);
        CHECK(strcmp(doing, nd100 ? "waiting for an ND-100 machine"
                                  : "waiting for an ND-500 machine") == 0);
        if (i == 0)
        {
            CHECK(sx_program_stop(ss, (uint32_t)waits + 1) == 0);
            CHECK(many_done(&m, waits) && strcmp(m.run[waits].msg, "aborted") == 0);
        }
    }
    many_key_ends(&m, 0, 'X');
    for (int n = 0; n < 1000 && sx_console_key_waits(m.c[places + 1]) == 0; n++)
    {
        SDL_Delay(5); /* the one that waits has a machine now */
    }
    many_key_ends(&m, 1, 'X');
    CHECK(sx_console_put_key(m.c[places + 1], 'X') == 0);
    CHECK(many_done(&m, places + 1) && m.run[places + 1].rc == 0);
    many_down(&m);
}

static void test_nd500_limit(void)
{
    limit(false);
}

static void test_nd100_limit(void)
{
    limit(true);
}

/* Run a file; its text must begin with before, the file's path and after (after NULL: with
 * before alone). */
static void text_of_run(SxRunner *r, SxSession *s, const char *path,
                        const char *before, const char *after)
{
    char msg[1024] = "";
    char want[1400];
    (void)snprintf(want, sizeof want, "%s%s%s", before, (after != NULL) ? path : "",
                   (after != NULL) ? after : "");
    CHECK(sx_run_program(r, s, path, "", msg, sizeof msg) == -1);
    if (strncmp(msg, want, strlen(want)) != 0)
    {
        printf("text '%s', expected '%s'\n", msg, want);
    }
    CHECK(strncmp(msg, want, strlen(want)) == 0);
}

/* The texts of runs that do not end by themselves. */
static void test_run_texts(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtxt") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/NONE.BPUN", dir);
    /* nd100x 3d30037: no host path in the refusal (BUGS S75) */
    text_of_run(r, s, path, "Cannot open the program file: ", NULL);
    (void)snprintf(path, sizeof path, "%s/HELD.BPUN", dir);
    CHECK(write_bpun(path, PROGRAM, 8) == 0);
    FILE *f = fopen(path, "r+b");
    CHECK(f != NULL && fseek(f, -1, SEEK_END) == 0 && fputc(1, f) == 1 && fclose(f) == 0);
    /* the file's name, not its host path (seen with the full /tmp path in the B2 sweep 2026-12-11) */
    text_of_run(r, s, path, "HELD.BPUN: a :BPUN that does not start by itself (action 1)", NULL);
    static const uint16_t UNKNOWN_MON[] = {0153145, 0153000};
    (void)snprintf(path, sizeof path, "%s/BADMON.BPUN", dir);
    CHECK(write_bpun(path, UNKNOWN_MON, 2) == 0);
    /* ndmonlib mon_calling.c (pin 135021d): the stop names the call without internal words */
    text_of_run(r, s, path, "\n[STOP] MON 145B from an ND-100 program is not built", NULL);
    (void)snprintf(path, sizeof path, "%s/NONE.DOM", dir);
    /* nd500x's text as it is: it names the file itself (nd500x 8062768), and a name in front would
     * stand before SINTRAN's own FREE SEGMENT NOT FOUND text, which lane 2 prints alone (BUGS S76) */
    text_of_run(r, s, path, "DOM load failed: NONE.DOM", NULL);
    static const uint16_t PRIVILEGED[] = {0150401, 0153000}; /* IOF */
    (void)snprintf(path, sizeof path, "%s/PRIV.BPUN", dir);
    CHECK(write_bpun(path, PRIVILEGED, 2) == 0);
    text_of_run(r, s, path, "\n  ERROR 24 AT   1001; PRIVILEGED INSTRUCTION\n\n", NULL);
    static const uint16_t ILLEGAL[] = {0140177, 0153000};
    (void)snprintf(path, sizeof path, "%s/ILLEG.BPUN", dir);
    CHECK(write_bpun(path, ILLEGAL, 2) == 0);
    text_of_run(r, s, path, "\n  ERROR 24 AT   1001; ILLEGAL INSTRUCTION\n\n", NULL);
    (void)snprintf(path, sizeof path, "%s/ECHO.BPUN", dir);
    CHECK(write_bpun(path, ECHO_PROGRAM, sizeof ECHO_PROGRAM / sizeof ECHO_PROGRAM[0]) == 0);
    sx_console_close(c); /* no key can come any more */
    text_of_run(r, s, path, "the program waits for input and none can come", NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 7);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static char *screen_text(SxConsole *c, char *buf, size_t size)
{
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    int col;
    int row;
    (void)sx_console_snapshot(c, grid, &col, &row);
    size_t n = 0;
    for (int r = 0; r < SX_CONSOLE_ROWS && n + SX_CONSOLE_COLS + 2 < size; r++)
    {
        memcpy(buf + n, grid[r], SX_CONSOLE_COLS);
        n += SX_CONSOLE_COLS;
        buf[n++] = '\n';
    }
    buf[n] = '\0';
    return buf;
}

typedef struct
{
    SxConsole *con;
    SxRunner *runner;
    SxSession *session;
} ShellArgs;

static int SDLCALL shell_thread(void *arg)
{
    ShellArgs *a = arg;
    return sx_shell_run(a->con, a->runner, a->session);
}

/* A :PROG whose header asks for a Bank 2 the file does not hold: header words 4 to 7 all 0 (Bank 2
 * 0..0, word 6 0) and the file ending after Bank 1, as (SYSTEM)MAC:PROG of the owner's test root.
 * SINTRAN III VSX/500 L reads Bank 2, gets NO SUCH PAGE (22B), gives MON 64B with error 310B and
 * starts the program as a 1-bank program (resident 013703B-013774B; nd100x src/ndlib/load_prog.c,
 * nd100x 438067e, which hands the warning over in Nd100Loaded.notice). sintranx prints it on the
 * user's terminal before the program runs, as 64B prints: CR LF, the text, CR LF (ndmonlib
 * mon_error_text.c, measured with MONPB). The program is one MON 0B, so the warning is all the
 * output. Before nd100x 438067e the load was refused ("Could not load Bank 2"); with it and no
 * print here the run is good and the output empty. */
static void test_prog_bank2_not_on_file(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/NOBANK2.PROG", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        /* the 512-byte header block, all 0: start 0, Bank 1 0..0, Bank 2 0..0; then word 0 of
         * Bank 1, MON 0B (153000B), big-endian */
        for (int i = 0; i < 512; i++)
        {
            (void)fputc(0, f);
        }
        (void)fputc(0153000 >> 8, f);
        (void)fputc(0153000 & 0xFF, f);
        CHECK(fclose(f) == 0);
    }
    CHECK(write_users(dir) == 0);

    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    if (r == NULL)
    {
        printf("runner: %s\n", why);
    }
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);

    char msg[1024] = "";
    const int rc = sx_run_program(r, s, path, "", msg, sizeof msg);
    if (rc != 0)
    {
        printf("run: %s\n", msg);
    }
    CHECK(rc == 0);
    static const char want[] = "\r\nWARNING; NO SUCH PAGE IN DATA BANK, PROGRAM STARTS AS 1-BANK\r\n";
    char out[256];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out - 1, NULL);
    out[n] = 0;
    CHECK(strcmp(out, want) == 0);
    if (strcmp(out, want) != 0)
    {
        printf("bytes: ");
        for (size_t i = 0; i < n; i++)
        {
            printf("%03o ", (unsigned char)out[i]);
        }
        printf("\n");
    }

    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)remove(path);
    remove_tree(dir);
}

/* Gives 70B with the text "LOGOUT'", then leaves (it is not reached when the log-out ends it). */
static const uint16_t LOGOUT_PROGRAM[] = {
    0044003,              /* 1000 LDA *+3    A = 1004B, the text */
    0153070,              /* 1001 MON 70     CallCommand */
    0153000,              /* 1002 MON 0      leave */
    0001004,              /* 1003 the text's address */
    ('L' << 8) | 'O',     /* 1004 "LOGOUT'" */
    ('G' << 8) | 'O',     /* 1005 */
    ('U' << 8) | 'T',     /* 1006 */
    ('\'' << 8),          /* 1007 */
};

/* LOGOUT through 70B from a program typed at the shell (UE-LOGIN-C03). Lane 2 (nd-lang probe MPBS,
 * SYSTEM, docs/measurements/lane-b-round7-2026-12-14.md section 5; ndmonlib 36b5304): the time
 * line and --EXIT--, then nothing - no CR LF and no @ - and ESCAPE gave the header and ENTER. So
 * the shell ends with 2, as after LOGOUT at the prompt (the caller then waits for ESCAPE and the
 * log-in, main.c shell_thread), and writes nothing after --EXIT--. */
static void test_nd100_70b_logout(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/LOGPROG.BPUN", dir);
    CHECK(write_bpun(path, LOGOUT_PROGRAM, (uint16_t)(sizeof LOGOUT_PROGRAM / sizeof LOGOUT_PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    int rc = -9;
    static const char typed[] = "logprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof typed; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)typed[i]) == 0);
    }
    /* No more keys: after the program the shell either ends (2, the log-out) or reads on until
     * the input's end (0) */
    sx_console_close(c);
    rc = sx_shell_run(c, r, s);
    char out[256];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out - 1, NULL);
    out[n] = 0;
    static const char tail[] = "--EXIT--\r\n";
    const bool ends = n >= sizeof tail - 1 && strcmp(out + n - (sizeof tail - 1), tail) == 0;
    CHECK(rc == 2);
    CHECK(ends);
    if (rc != 2 || !ends)
    {
        printf("rc %d bytes: %s\n", rc, out);
    }
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Gives 70B with the text "MODE QMD:MODE,QMO:TEMP'", then leaves. */
static const uint16_t MODE_PROGRAM[] = {
    0044003,          /* 1000 LDA *+3    A = 1004B, the text */
    0153070,          /* 1001 MON 70     CallCommand */
    0153000,          /* 1002 MON 0      leave */
    0001004,          /* 1003 the text's address */
    ('M' << 8) | 'O', /* 1004 "MODE QMD:MODE,QMO:TEMP'" */
    ('D' << 8) | 'E', (' ' << 8) | 'Q', ('M' << 8) | 'D', (':' << 8) | 'M', ('O' << 8) | 'D',
    ('E' << 8) | ',', ('Q' << 8) | 'M', ('O' << 8) | ':', ('T' << 8) | 'E', ('M' << 8) | 'P',
    ('\'' << 8),
};

/* MODE through 70B from a program typed at the shell (ADA-INST-DD-A00). Lane 2 (nd-lang probe MPDA,
 * SYSTEM, docs/measurements/lane-b-round11-2026-12-14.md section 1; ndmonlib b8519fc): the 70B
 * comes back at P+1 and, after the program has ended, the job's lines are carried out with their
 * echo in the output file. So the job makes QMDX:TEMP and its echo is in QMO:TEMP. */
static void test_nd100_70b_mode(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/MODEPROG.BPUN", dir);
    CHECK(write_bpun(path, MODE_PROGRAM, (uint16_t)(sizeof MODE_PROGRAM / sizeof MODE_PROGRAM[0])) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/QMD.MODE", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("@CREATE-FILE QMDX:TEMP,0\r\n", f);
        (void)fclose(f);
    }
    (void)snprintf(path, sizeof path, "%s/SYSTEM/QMO.TEMP", dir);
    f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fclose(f);
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    static const char typed[] = "modeprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof typed; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)typed[i]) == 0);
    }
    sx_console_close(c);
    const int rc = sx_shell_run(c, r, s);
    char out[1024];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out - 1, NULL);
    out[n] = 0;
    CHECK(rc == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/QMDX.TEMP", dir);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fclose(f);
    }
    (void)snprintf(path, sizeof path, "%s/SYSTEM/QMO.TEMP", dir);
    char file[1024] = "";
    f = fopen(path, "rb");
    if (f != NULL)
    {
        const size_t got = fread(file, 1, sizeof file - 1, f);
        file[got] = 0;
        (void)fclose(f);
    }
    const bool echo = strstr(file, "CREATE-FILE QMDX:TEMP,0") != NULL;
    CHECK(echo);
    CHECK(strstr(out, "CREATE-FILE QMDX") == NULL); /* the echo is not on the terminal */
    if (!echo || f == NULL)
    {
        printf("rc %d terminal: %s\nfile: %s\n", rc, out, file);
    }
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* The ND-1xx machine setting reaches the nd100x machine (owner, 2026-12-18; nd-lang
 * docs/nd1xx-machine-setting-2026-12-18.md): with SINTRANX/settings/ND100.json saying 120, 32 and 1, a program
 * run at the shell runs on nd100x's ND120CX model with the 32-bit floating point and paging system I (MMS1). (262B's bytes for each
 * machine are ndmonlib's test, test_calling.c test_262B_machine.) */
static void test_nd100_machine_setting(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    static const uint16_t leave[] = {0153000}; /* MON 0 */
    (void)snprintf(path, sizeof path, "%s/SYSTEM/LEAVE.BPUN", dir);
    CHECK(write_bpun(path, leave, 1u) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/ND100.json", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{ \"cpu\": 120, \"fpu\": 32, \"mmu\": 1 }\n", f);
        (void)fclose(f);
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    static const char typed[] = "leave:bpun\r";
    for (size_t i = 0; i + 1 < sizeof typed; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)typed[i]) == 0);
    }
    sx_console_close(c);
    CHECK(sx_shell_run(c, r, s) == 0);
    int cpu = 0;
    int fpu = 0;
    int mmu = 0;
    sx_nd100_machine(&cpu, &fpu, &mmu);
    CHECK(cpu == 120 && fpu == 32 && mmu == 1);
    if (cpu != 120 || fpu != 32 || mmu != 1)
    {
        printf("nd100x machine: CPU %d, %d-bit floating point, paging system %d\n", cpu, fpu, mmu);
    }
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Runs the words as SYSTEM's EPROG:BPUN, typed at the shell, and gives back what the console got. */
static void run_end_program(const uint16_t *words, uint16_t n, char *out, size_t size)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/EPROG.BPUN", dir);
    CHECK(write_bpun(path, words, n) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    static const char typed[] = "eprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof typed; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)typed[i]) == 0);
    }
    sx_console_close(c);
    (void)sx_shell_run(c, r, s);
    const size_t got = sx_console_output_since(c, 0, out, size - 1, NULL);
    out[got] = 0;
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static bool ends_with(const char *s, const char *tail)
{
    const size_t n = strlen(s);
    const size_t t = strlen(tail);
    return n >= t && strcmp(s + n - t, tail) == 0;
}

/* The program's end before the error device's block: run_end_program runs in a window that took terminal 1, so
 * after the @ comes the block, as lane 2 printed it on terminal 1 (P2-4, see errormessage_bpun). True when the
 * bytes before the block end with tail and the block is there. */
static bool ends_before_block(const char *s, const char *tail)
{
    const char *block = strstr(s, "\r\nERROR   * 15B:");
    if (block == NULL)
    {
        return false;
    }
    const size_t n = (size_t)(block - s);
    const size_t t = strlen(tail);
    return n >= t && strncmp(block - t, tail, t) == 0;
}

/* A program that ndmonlib ends with a run-time error line writes the whole tail SINTRAN III prints,
 * the command loop's CR LF included, so the shell adds none. Lane 2 on terminal 2 for
 * UE-PSERVER-C03 (nd-lang docs/measurements/mon36-lane2-2026-12-14.md section 2): "    105", CR LF,
 * CR LF, "@"; sintranx printed one CR LF more. 342B ends the same way (ndmonlib
 * mon_nd100_illegal_monitor_call). A program's own MON 0B end still gets the loop's CR LF. */
static void test_nd100_error_end_crlf(void)
{
    static const uint16_t illegal[] = {
        0153342, /* 1000 MON 342   UELAMUFunction: ILLEGAL MONITOR CALL, the program ends */
        0153000, /* 1001 MON 0     not reached */
    };
    char out[512];
    run_end_program(illegal, 2, out, sizeof out);
    /* Since ndmonlib 9433440 (BUGS M105) the error device's block follows the @ on terminal 1, as lane 2 printed it
     * for 142B and 105B, so the tail is checked before the block. */
    const bool one = ends_before_block(out, "ILLEGAL MONITOR CALL\r\n    342\r\n\r\n@");
    CHECK(one);
    if (!one)
    {
        printf("error end bytes: %s\n", out);
    }
    static const uint16_t leave[] = {
        0153000, /* 1000 MON 0     leave */
    };
    run_end_program(leave, 1, out, sizeof out);
    const bool normal = ends_with(out, "eprog:bpun\r\n\r\n@");
    CHECK(normal);
    if (!normal)
    {
        printf("MON 0 end bytes: %s\n", out);
    }
    /* 65B ErrorMessage with A 10066B, as UE-FUNC-NO-B01 and UE-PMAN-NO-B00 make it. Lane 2, nd-lang probe
     * QERA (docs/measurements/65b-lane2-2026-12-17.md): "<", CR LF, the empty text, CR LF, then the command
     * loop's CR LF and the @; the program ended at the call. */
    static const uint16_t qera[] = {
        0171001,       /* 1000 SAT 1     device 1: the terminal */
        0170400 | '<', /* 1001 SAA '<' */
        0153002,       /* 1002 MON 2     OUTBT; skips the next word on success */
        0170400,       /* 1003 SAA 0     (error path, skipped) */
        0044002,       /* 1004 LDA *+2   A = 10066B */
        0153065,       /* 1005 MON 65    ErrorMessage: the program ends */
        0010066,       /* 1006 the error number */
    };
    run_end_program(qera, 7, out, sizeof out);
    const bool qera_end = ends_before_block(out, "<\r\n\r\n\r\n@");
    CHECK(qera_end);
    if (!qera_end)
    {
        printf("65B 10066B end bytes: %s\n", out);
    }
    /* The same with A 56B, as ACC-S-32-203900A and ACC-S-48-203899B make it after their own failed open. Lane 2,
     * nd-lang probe MONQR run again on 2026-12-17: "<", CR LF, NO SUCH FILE NAME, CR LF, CR LF, "@". */
    uint16_t monqr[7];
    memcpy(monqr, qera, sizeof monqr);
    monqr[6] = 056;
    run_end_program(monqr, 7, out, sizeof out);
    const bool monqr_end = ends_before_block(out, "<\r\nNO SUCH FILE NAME\r\n\r\n@");
    CHECK(monqr_end);
    if (!monqr_end)
    {
        printf("65B 56B end bytes: %s\n", out);
    }
}

/* Runs EPROG:BPUN that gives the text (it must end in ') through 70B, then leaves, and checks that
 * the screen names the stop. */
static void check_70b_stop(const char *text, const char *named)
{
    uint16_t words[64] = {
        0044003, /* 1000 LDA *+3    A = 1004B, the text */
        0153070, /* 1001 MON 70     CallCommand */
        0153000, /* 1002 MON 0      leave */
        0001004, /* 1003 the text's address */
    };
    uint16_t n = 4;
    const size_t len = strlen(text);
    for (size_t i = 0; i < len && n < 64; i += 2)
    {
        const uint16_t hi = (uint16_t)(unsigned char)text[i];
        const uint16_t lo = i + 1 < len ? (uint16_t)(unsigned char)text[i + 1] : 0;
        words[n++] = (uint16_t)((hi << 8) | lo);
    }
    char out[1024];
    run_end_program(words, n, out, sizeof out);
    const bool said = strstr(out, named) != NULL;
    CHECK(said);
    if (!said)
    {
        printf("70B '%s' screen: %s\n", text, out);
    }
}

/* MODE through 70B in the forms lane 2 did not measure or ndmonlib has not built (ndmonlib BUGS M154,
 * nd-lang docs/measurements/lane-b-round11-2026-12-14.md section 1): each stops the program by name on
 * the screen, never silently. */
static void test_nd100_70b_mode_stops(void)
{
    /* The screen breaks the stop text into 80-column lines, and ndmonlib keeps only the first 60
     * characters of the reason (mon_command.c, "%.60s"; sintranx BUGS S-entry "70B stop reason cut"),
     * so the checks look for a part that stays on one line. */
    check_70b_stop("MODE QMD:MODE'", "MODE through 70B without both files on the");
    check_70b_stop("MODE NOSUCH:MODE,QMO:TEMP'", "MODE through 70B with an input");
}

/* A real run: nd100x loads the :BPUN, MON 2B writes to the window, MON 0B ends it. Then the
 * same program again, typed by name at the shell. */
static void test_run_nd100_program(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    /* In SYSTEM's folder, where SINTRAN III's lookup finds it for any user (ndmonlib
     * mon_command_program); the user list names the logged-in GUEST. */
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/OKPROG.BPUN", dir);
    CHECK(write_bpun(path, PROGRAM, (uint16_t)(sizeof PROGRAM / sizeof PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);

    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    if (r == NULL)
    {
        printf("runner: %s\n", why);
    }
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);

    char msg[1024] = "";
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    const int rc = sx_run_program(r, s, path, "", msg, sizeof msg);
    if (rc != 0)
    {
        printf("run: %s\n", msg);
    }
    CHECK(rc == 0);
    CHECK(strncmp(screen_text(c, text, sizeof text), "OK", 2) == 0);

    /* From the shell: the name typed in lower case, with its type (no type finds :PROG only,
     * as on lane 2), finds SYSTEM's OKPROG:BPUN. */
    SxConsole *c2 = sx_console_create();
    SxSession *s2 = sx_session_create(r, c2, "SYSTEM", 0);
    ShellArgs args = {c2, r, s2};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &args);
    CHECK(t != NULL);
    static const char typed[] = "okprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof typed; i++)
    {
        CHECK(sx_console_put_key(c2, (uint16_t)typed[i]) == 0);
    }
    /* Wait for the prompt after the program, "@" on row 2: read the screen, and when it is
     * not there yet wait for the next change (5 s at most per change). */
    bool done = false;
    for (;;)
    {
        char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c2, grid, NULL, NULL);
        (void)screen_text(c2, text, sizeof text);
        done = (grid[2][0] == '@');
        if (done || sx_console_wait_change(c2, gen, 5000) != 0)
        {
            break;
        }
    }
    CHECK(done);
    if (!done)
    {
        printf("screen:\n%.*s\n", 4 * (SX_CONSOLE_COLS + 1), text);
    }
    CHECK(strncmp(text, "@okprog:bpun", 12) == 0);
    CHECK(strncmp(text + SX_CONSOLE_COLS + 1, "OK", 2) == 0);
    /* The bytes as written: the @ at the start of the line with no CR before it, and after the
     * program's MON 0B SINTRAN III's CR LF before the next @ (lane-2 MON trace after EXIT at
     * COS-CONN-TO-E02's C-T:: 2B of 215B and 012B from CRLF 026750, then the @; nd-lang
     * docs/measurements/moned-keys-lane2-2026-12-09.md section 1). */
    {
        char out[128];
        const size_t n = sx_console_output_since(c2, 0, out, sizeof out - 1, NULL);
        out[n] = 0;
        CHECK(strcmp(out, "@okprog:bpun\r\nOK\r\n@") == 0);
        if (strcmp(out, "@okprog:bpun\r\nOK\r\n@") != 0)
        {
            printf("bytes: ");
            for (size_t i = 0; i < n; i++)
            {
                printf("%03o ", (unsigned char)out[i]);
            }
            printf("\n");
        }
    }
    sx_console_close(c2);
    SDL_WaitThread(t, NULL);

    /* A MON call ndmonlib has no handler for (145B: no mon_145B_ file in ndmonlib
     * src/handlers) stops the program by name; the run must say so, not report an end. */
    static const uint16_t UNKNOWN_MON[] = {0153145, 0153000};
    char path2[600];
    (void)snprintf(path2, sizeof path2, "%s/BADMON.BPUN", dir);
    CHECK(write_bpun(path2, UNKNOWN_MON, 2) == 0);
    msg[0] = '\0';
    CHECK(sx_run_program(r, s, path2, "", msg, sizeof msg) == -1);
    printf("stop text: %s\n", msg);
    CHECK(msg[0] != '\0');
    (void)remove(path2);

    sx_session_destroy(r, s2);
    sx_console_destroy(c2);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 3); /* twice OKPROG, and BADMON, which was stopped */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)remove(path);
    remove_tree(dir);
}

/* A word at @ that names a reentrant subsystem runs the subsystem from its segment, not a file
 * (nd-lang docs/measurements/reentrant-subsystem-start-2026-12-09.md: NOTIS-DS, FILE-RESTORE-A and
 * BATCH-PG ran their subsystems on lane 2). Segment 132B (OKSEG), one page at LOGAD 100B (program
 * page 0) with PROGRAM's words from address 0, the subsystem OKSUB starting at 0B, as ndmonlib's
 * SEGMENTS.JSON and SEGMENTS/132.SEG keep them. */
static void test_reentrant_subsystem(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    (void)snprintf(path, sizeof path, "%s/SEGMENTS.JSON", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("{\"first_free\": 91, \"segments\": [{\"name\": \"OKSEG\", \"number\": 90, \"file\": \"(SYSTEM)OKPROG\", \"pages\": 1, \"logad\": 64, \"sgsta\": 57344}], \"reentrant\": [{\"name\": \"OKSUB\", \"start\": 0, \"restart\": 1, \"segment\": 90}]}\n", f);
        (void)fclose(f);
    }
    (void)snprintf(path, sizeof path, "%s/SEGMENTS", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SEGMENTS/132.SEG", dir);
    f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        /* "OK" CR LF, as WP-PRINT ends its text with CR LF: the line end and the empty line after it are then
         * apart on the screen */
        static const uint16_t OK_LINE[] = {
            0171001,       /* SAT 1      device 1: the terminal */
            0170400 | 'O', /* SAA 'O' */
            0153002,       /* MON 2      OUTBT; skips the next word on success */
            0170400,       /* SAA 0      (error path, skipped) */
            0170400 | 'K', /* SAA 'K' */
            0153002,       /* MON 2 */
            0170400,       /* SAA 0 */
            0170400 | 015, /* SAA CR */
            0153002,       /* MON 2 */
            0170400,       /* SAA 0 */
            0170400 | 012, /* SAA LF */
            0153002,       /* MON 2 */
            0170400,       /* SAA 0 */
            0153000,       /* MON 0      leave */
        };
        const size_t n = sizeof OK_LINE / sizeof OK_LINE[0];
        for (size_t w = 0; w < 1024u; w++)
        {
            const uint16_t v = (w < n) ? OK_LINE[w] : 0u;
            (void)fputc(v >> 8, f);
            (void)fputc(v & 0377, f);
        }
        (void)fclose(f);
    }

    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);

    char found[1024] = "";
    const char *args = NULL;
    const int rc = sx_session_program(r, s, "OKS", found, sizeof found, &args, why, sizeof why);
    if (rc != 2)
    {
        printf("OKS: %d %s\n", rc, why);
    }
    CHECK(rc == 2 && strcmp(found, "OKSUB") == 0 && args != NULL);
    char msg[1024] = "";
    const int ran = sx_run_subsystem(r, s, "", msg, sizeof msg);
    if (ran != 0)
    {
        printf("run: %s\n", msg);
    }
    CHECK(ran == 0);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strncmp(screen_text(c, text, sizeof text), "OK", 2) == 0);

    /* Typed at the @ prompt: after the subsystem's MON 0B SINTRAN III's command loop prints CR LF before the @,
     * as after a :PROG. Lane 2 (WP-PRINT, the NOTIS subsystem, and (NOTIS)WP-PRINT-N09 the same, nd-lang core
     * round 41): "SPRINT not started." CR LF, then an empty line, then the @; the subsystem form here left the
     * empty line out. */
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    shell_line(c, s, "OKSUB");
    screen_text(c, text, sizeof text);
    const char *typed = strstr(text, "@OKSUB");
    CHECK(typed != NULL);
    if (typed != NULL)
    {
        /* rows: "@OKSUB", "OK", an empty row, "@" */
        const char *row2 = strchr(typed, '\n');
        const char *row3 = (row2 != NULL) ? strchr(row2 + 1, '\n') : NULL;
        const char *row4 = (row3 != NULL) ? strchr(row3 + 1, '\n') : NULL;
        const bool ok = row2 != NULL && strncmp(row2 + 1, "OK", 2) == 0 && row3 != NULL && row3[1] == ' ' &&
                        row3[2] == ' ' && row4 != NULL && row4[1] == '@';
        if (!ok)
        {
            printf("%s\n", text);
        }
        CHECK(ok);
    }
    sx_console_close(c);
    SDL_WaitThread(t, NULL);

    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 2); /* the direct run and the one typed at @ */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A real ND-500 run: the :DOM named by SX_TEST_DOM (tests/data/TRAP2.DOM: nd-lang's TRAP2 PLANC
 * program built by our own tools, tests/data/README.md) runs on nd500x with every MON call and
 * every ndmonlib step of the run library on the kernel thread. Its expected output is nd-lang's
 * tests/oracle/traps/TRAP2.out, made by the real PLANC-500 G compiler's program on nd500x.
 * Fails when SX_TEST_DOM is unset. */
static void test_run_nd500_program(void)
{
    const char *dom = getenv("SX_TEST_DOM");
    if (dom == NULL || dom[0] == '\0')
    {
        printf("SX_TEST_DOM is not set: the path of tests/data/TRAP2.DOM\n");
    }
    CHECK(dom != NULL && dom[0] != '\0');
    if (dom == NULL || dom[0] == '\0')
    {
        return;
    }
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxdom") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    if (r == NULL)
    {
        printf("runner: %s\n", why);
    }
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    char msg[1024] = "";
    const int rc = sx_run_program(r, s, dom, "", msg, sizeof msg);
    if (rc != 0)
    {
        printf("run: %s\n", msg);
    }
    CHECK(rc == 0);
    char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    (void)sx_console_read_grid(c, grid, NULL, NULL);
    static const char *const EXPECTED[] = {"START AFTER   2147483647", "ADD4 -2147483648",
                                           "ADD2       -32768"};
    for (int i = 0; i < 3; i++)
    {
        const bool same = strncmp(grid[i], EXPECTED[i], strlen(EXPECTED[i])) == 0;
        if (!same)
        {
            printf("row %d: %.*s\n", i, SX_CONSOLE_COLS, grid[i]);
        }
        CHECK(same);
    }
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Types one line at the shell and waits until the session counts it as finished. */
static void shell_line(SxConsole *c, SxSession *s, const char *line)
{
    SxLineResult before;
    sx_session_result(s, &before);
    for (const char *p = line; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    (void)sx_console_put_key(c, 015);
    /* Waits for the line's end (the shell publishes it once the next @ prompt is drawn), woken by
     * the screen's change signal. At most 300 s, then a failed check: it gave up silently after
     * 10 s before, and under valgrind CHANGE-PASSWORD (pbkdf2) took longer, so the next check
     * read a screen and USERS.JSON from before the line had ended. */
    SxLineResult now;
    const uint64_t deadline = SDL_GetTicks() + 300000u;
    for (;;)
    {
        sx_session_result(s, &now);
        if (now.lines > before.lines)
        {
            return;
        }
        if (SDL_GetTicks() >= deadline)
        {
            printf("shell_line: \"%s\" not finished in 300 s\n", line);
            CHECK(false);
            return;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
}

/* CREATE-FILE, LIST-FILES and DELETE-FILE typed at the shell are carried out by ndmonlib for the
 * terminal's session (user GUEST, the file in <root>/GUEST); a second CREATE-FILE prints
 * SINTRAN III's FILE ALREADY EXISTS. A command ndmonlib does not have still says so. */
static void test_shell_file_commands(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcmd") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    /* A user missing from USERS.JSON is refused; GUEST is in it. */
    CHECK(sx_runner_check_user(r, "NOBODY", why, sizeof why) != 0);
    CHECK(strstr(why, "USERS.JSON") != NULL);
    CHECK(sx_runner_check_user(r, "GUEST", why, sizeof why) == 0);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    char file[600];
    (void)snprintf(file, sizeof file, "%s/GUEST/SXTEST.DATA", dir);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    shell_line(c, s, "CRE-FI SXTEST:DATA,0");
    struct stat st;
    CHECK(stat(file, &st) == 0);
    shell_line(c, s, "CRE-FI SXTEST:DATA,0");
    CHECK(strstr(screen_text(c, text, sizeof text), "FILE ALREADY EXISTS") != NULL);
    /* LIST-FILES with no parameters asks FILE NAME: and OUTPUT FILE: (lane 2); the answers are
     * typed ahead, the empty second one lists on the terminal. */
    shell_line(c, s, "LIST-FILES\rSXTEST\r");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "FILE NAME: SXTEST") != NULL);
    CHECK(strstr(text, "OUTPUT FILE: ") != NULL);
    CHECK(strstr(text, "SXTEST:DATA") != NULL);
    if (strstr(text, "SXTEST:DATA") == NULL)
    {
        printf("%s\n", text);
    }
    /* A space, then a comma: the file name is empty (every file) and the output is TERMINAL;
     * nothing is asked. */
    shell_line(c, s, "LIST-FILES ,TERMINAL");
    screen_text(c, text, sizeof text);
    const char *at = strstr(text, "@LIST-FILES ,TERMINAL");
    CHECK(at != NULL && strstr(at, "SXTEST:DATA") != NULL && strstr(at, "OUTPUT FILE") == NULL);
    shell_line(c, s, "DELETE-FILE SXTEST:DATA");
    if (stat(file, &st) == 0)
    {
        printf("%s\n", screen_text(c, text, sizeof text));
    }
    CHECK(stat(file, &st) != 0);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Row n of the screen with the blanks at its end taken off. */
static const char *screen_row(SxConsole *c, int n)
{
    static char rows[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    static char line[SX_CONSOLE_COLS + 1];
    int col;
    int row;
    (void)sx_console_snapshot(c, rows, &col, &row);
    int len = SX_CONSOLE_COLS;
    while (len > 0 && rows[n][len - 1] == ' ')
    {
        len--;
    }
    memcpy(line, rows[n], (size_t)len);
    line[len] = '\0';
    return line;
}

/* ESCAPE at a question a command asks at @: the command is dropped, CR LF and the @ come, and the
 * next line runs as a command of its own. Lane 2 (SINTRAN III VSX/500 L on nd100x), HELP's
 * question: `@HELP` CR LF `COMMAND: `, ESCAPE, CR LF `@` (nd-lang docs/measurements/
 * silent-rows-2026-12-23.md, the run kept as notis-lane n4; the same after ID-USSERVER-B03, n5).
 * Before, the shell skipped the key, so the next line became HELP's answer. */
static void test_shell_escape_at_question(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxescq") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    SxLineResult before;
    sx_session_result(s, &before);
    static const char HELP_KEYS[] = "HELP\r";
    for (const char *p = HELP_KEYS; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    /* The question on the screen, woken by the screen's change signal; at most 300 s. */
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    const uint64_t deadline = SDL_GetTicks() + 300000u;
    while (strstr(screen_text(c, text, sizeof text), "COMMAND: ") == NULL)
    {
        if (SDL_GetTicks() >= deadline)
        {
            printf("escape_at_question: no COMMAND: question in 300 s\n%s\n", text);
            CHECK(false);
            break;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
    (void)sx_console_put_key(c, 033);
    /* The dropped HELP line counts as a line once the @ is drawn again; then the next line. Without
     * the ESCAPE taken, HELP stays at its question and this wait ends at the 300 s limit. */
    SxLineResult now;
    sx_session_result(s, &now);
    while (now.lines <= before.lines && SDL_GetTicks() < deadline)
    {
        static char grid2[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid2, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
        sx_session_result(s, &now);
    }
    CHECK(now.lines > before.lines);
    shell_line(c, s, "CRE-FI SXESC:DATA,0");

    int at = -1;
    for (int n = 0; n < SX_CONSOLE_ROWS; n++)
    {
        if (strcmp(screen_row(c, n), "@HELP") == 0)
        {
            at = n;
            break;
        }
    }
    CHECK(at >= 0 && at + 2 < SX_CONSOLE_ROWS);
    if (at >= 0 && at + 2 < SX_CONSOLE_ROWS)
    {
        CHECK(strcmp(screen_row(c, at + 1), "COMMAND:") == 0);
        CHECK(strcmp(screen_row(c, at + 2), "@CRE-FI SXESC:DATA,0") == 0);
    }
    char file[600];
    (void)snprintf(file, sizeof file, "%s/GUEST/SXESC.DATA", dir);
    struct stat st;
    CHECK(stat(file, &st) == 0); /* the line after the ESCAPE ran as a command */
    if (stat(file, &st) != 0)
    {
        printf("%s\n", screen_text(c, text, sizeof text));
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A :BPUN that runs a privileged instruction, typed at the shell (BUGS S75): SINTRAN III VSX/500 L
 * (lane 2) prints, after the command's line, one empty line, the ERROR 24 line, two empty lines
 * and the @, and no dump line (nd-lang docs/measurements/bpun-standalone-b3-2026-12-10.md section 4,
 * CACHE-2063D: CR LF, the line, CR LF, CR LF, CR LF, @). The dump file is still written (ndmonlib
 * docs/dump-files.md).
 * console: the program runs on terminal 1, the console; lane 2 then prints, after the @, the
 * error device's report, the console being the error device (nd-lang
 * docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md, CACHE-2063D:
 * "\r\nERROR   * 15B:44B * 1988-12-16 09:34:43 * BAK01.15221B\r\n          SINTRAN III Runtime
 * System\r\n          Privileged instruction\r\n", no @ after it). On another terminal nothing is
 * printed (BUGS S75: measured on terminal 39). The clock is pinned to SINTRAN III's
 * 1988-12-16 09:34:43 for the date. */
typedef struct
{
    const char *name;  /* the :BPUN's name */
    uint16_t word;     /* the faulting word, at 1000B */
    const char *error; /* the terminal's ERROR line */
    const char *code;  /* the error device's 15B:<n> */
    const char *text;  /* the error device's text line */
} FaultCase;

static const FaultCase PRIVILEGED_CASE = {"PRIV", 0150401, /* IOF */
                                          "  ERROR 24 AT   1001; PRIVILEGED INSTRUCTION", "15B:44B",
                                          "          Privileged instruction"};

static void fault_bpun(bool console, const FaultCase *f);

/* Copies a file byte for byte; 0 or -1. */
static int copy_bytes(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (in == NULL)
    {
        return -1;
    }
    FILE *out = fopen(to, "wb");
    if (out == NULL)
    {
        (void)fclose(in);
        return -1;
    }
    char buf[4096];
    size_t n;
    int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
    {
        if (fwrite(buf, 1, n, out) != n)
        {
            rc = -1;
        }
    }
    (void)fclose(in);
    return (fclose(out) == 0) ? rc : -1;
}

/* PLAN E4, the owner's extension (2026-12-09; core.c sx_core_start, guide chapter 3): a bare name
 * typed at @ that finds no :PROG finds a :BPUN, then a :DOM. TRAP2 with only TRAP2:DOM in SYSTEM's
 * folder runs on nd500x and prints its three lines; OKPROG with both OKPROG:BPUN and OKPROG:DOM
 * runs the :BPUN ("OK"). On lane 2 both give NO SUCH FILE NAME (nd-lang
 * docs/measurements/bare-name-dom-2026-12-09.md): not SINTRAN III's behaviour. */
static void test_shell_bare_name_dom(void)
{
    const char *dom = getenv("SX_TEST_DOM");
    CHECK(dom != NULL && dom[0] != '\0');
    if (dom == NULL || dom[0] == '\0')
    {
        return;
    }
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxbare") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/TRAP2.DOM", dir);
    CHECK(copy_bytes(dom, path) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/OKPROG.DOM", dir);
    CHECK(copy_bytes(dom, path) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/OKPROG.BPUN", dir);
    CHECK(write_bpun(path, PROGRAM, (uint16_t)(sizeof PROGRAM / sizeof PROGRAM[0])) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    shell_line(c, s, "trap2");
    shell_line(c, s, "okprog");
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    (void)screen_text(c, text, sizeof text);
    /* TRAP2's last line ends with its own CR LF; the command loop's CR LF after the program's end
     * then gives the empty row (shell.c program_said). */
    char want[9 * (SX_CONSOLE_COLS + 1) + 1];
    (void)snprintf(want, sizeof want, "%-*s\n%-*s\n%-*s\n%-*s\n%-*s\n%-*s\n%-*s\n@", SX_CONSOLE_COLS,
                   "@trap2", SX_CONSOLE_COLS, "START AFTER   2147483647", SX_CONSOLE_COLS,
                   "ADD4 -2147483648", SX_CONSOLE_COLS, "ADD2       -32768", SX_CONSOLE_COLS, "",
                   SX_CONSOLE_COLS, "@okprog", SX_CONSOLE_COLS, "OK");
    const bool same = strstr(text, want) != NULL;
    if (!same)
    {
        printf("%s\n", text);
    }
    CHECK(same);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 2);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static void privileged_bpun(bool console)
{
    fault_bpun(console, &PRIVILEGED_CASE);
}

static void fault_bpun(bool console, const FaultCase *f)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxprv") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    const uint16_t words[] = {f->word, 0153000};
    (void)snprintf(path, sizeof path, "%s/SYSTEM/%s.BPUN", dir, f->name);
    CHECK(write_bpun(path, words, 2) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    if (console)
    {
        sx_runner_set_console(r, c);
    }
    SxSession *s = console ? sx_session_create_console(r, "SYSTEM", 0)
                           : sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    mon_clock_set_deterministic((time_t)598268083); /* 1988-12-16 09:34:43 */
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char command[40];
    (void)snprintf(command, sizeof command, "%s:BPUN", f->name);
    shell_line(c, s, command);
    char echo[48];
    (void)snprintf(echo, sizeof echo, "@%s", command);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    (void)screen_text(c, text, sizeof text);
    char want[6 * (SX_CONSOLE_COLS + 1) + 1];
    (void)snprintf(want, sizeof want, "%-*s\n%-*s\n%-*s\n%-*s\n%-*s\n@", SX_CONSOLE_COLS,
                   echo, SX_CONSOLE_COLS, "", SX_CONSOLE_COLS, f->error, SX_CONSOLE_COLS, "",
                   SX_CONSOLE_COLS, "");
    const bool same = strstr(text, want) != NULL;
    if (!same)
    {
        printf("%s\n", text);
    }
    CHECK(same);
    CHECK(strstr(text, "dump") == NULL);
    char head[80];
    (void)snprintf(head, sizeof head, "ERROR   * %s * 1988-12-16 09:34:43 * BAK01.1001B", f->code);
    char report[4 * (SX_CONSOLE_COLS + 1) + 1];
    (void)snprintf(report, sizeof report, "%-*s\n%-*s\n%-*s\n%-*s\n", SX_CONSOLE_COLS, "@",
                   SX_CONSOLE_COLS, head, SX_CONSOLE_COLS, "          SINTRAN III Runtime System",
                   SX_CONSOLE_COLS, f->text);
    /* The session is on terminal 1 either way: as the console, or as a window that took terminal 1 because no
     * console was set (the desktop's only terminal). The error device is terminal 1, so its block is shown in
     * that window too (the owner's answer to question 41, "a console window"; FILE-MAN-EN-C00, DEBUGGER and
     * DEBUGGER-F01 on the desktop's terminal 1, application lane 2026-12-23). */
    const bool has_report = strstr(text, report) != NULL;
    if (!has_report)
    {
        printf("%s\n", text);
    }
    CHECK(has_report);
    mon_clock_clear_deterministic();
    /* The dump goes to the dump folder beside the root, not into the user's area (owner
     * 2026-12-11, PLAN B7; ndmonlib 590a44b: <root>-DUMPS/<USER>/NAME-nnn.DUMP). */
    struct stat st;
    (void)snprintf(path, sizeof path, "%s/SYSTEM/%s-001.DUMP", dir, f->name);
    CHECK(stat(path, &st) != 0);
    (void)snprintf(path, sizeof path, "%s-DUMPS/SYSTEM/%s-001.DUMP", dir, f->name);
    CHECK(stat(path, &st) == 0);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_runner_destroy(r); /* before the console: terminal 1's console is the runner's */
    sx_console_destroy(c);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
    (void)snprintf(path, sizeof path, "%s-DUMPS", dir);
    CHECK(stat(path, &st) != 0); /* the test leaves nothing behind */
}

static void test_shell_privileged_bpun(void)
{
    privileged_bpun(false);
}

static void test_shell_privileged_bpun_console(void)
{
    privileged_bpun(true);
}

/* 65B ErrorMessage with A 56B from a :BPUN (SAA 56B at 1000B, MON 65B at 1001B, so the return address is
 * 1002B). Lane 2 on terminal 1 (new-planc docs/measurements/p2-3-to-p2-7-lane2-2026-12-20.md, P2-4): CR LF,
 * NO SUCH FILE NAME, CR LF, the command loop's CR LF and @, then the error device's block after the @:
 * "ERROR   * 15B:35B * <date> * BAK01.<return address>B", and three lines indented 10 (ndmonlib M173). On
 * another terminal the block is the console's and is printed nowhere (BUGS S75). */
static void errormessage_bpun(bool console)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sx65b") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    const uint16_t words[] = {0170456, 0153065}; /* SAA 56B, MON 65B */
    (void)snprintf(path, sizeof path, "%s/SYSTEM/E65.BPUN", dir);
    CHECK(write_bpun(path, words, 2) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    if (console)
    {
        sx_runner_set_console(r, c);
    }
    SxSession *s =
        console ? sx_session_create_console(r, "SYSTEM", 0) : sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    mon_clock_set_deterministic((time_t)598268083); /* 1988-12-16 09:34:43 */
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    shell_line(c, s, "E65:BPUN");
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    (void)screen_text(c, text, sizeof text);
    char want[5 * (SX_CONSOLE_COLS + 1) + 1];
    (void)snprintf(want, sizeof want, "%-*s\n%-*s\n%-*s\n%-*s\n@", SX_CONSOLE_COLS, "@E65:BPUN",
                   SX_CONSOLE_COLS, "", SX_CONSOLE_COLS, "NO SUCH FILE NAME", SX_CONSOLE_COLS, "");
    char report[5 * (SX_CONSOLE_COLS + 1) + 1];
    (void)snprintf(report, sizeof report, "%-*s\n%-*s\n%-*s\n%-*s\n%-*s\n", SX_CONSOLE_COLS, "@",
                   SX_CONSOLE_COLS, "ERROR   * 15B:35B * 1988-12-16 09:34:43 * BAK01.1002B",
                   SX_CONSOLE_COLS, "          SINTRAN III Runtime System", SX_CONSOLE_COLS,
                   "          File-system error", SX_CONSOLE_COLS, "          No such file name");
    const bool same = strstr(text, want) != NULL;
    /* On terminal 1 either way, the console or a window that took terminal 1 (see fault_bpun). */
    const bool has_report = strstr(text, report) != NULL;
    if (!same || !has_report)
    {
        printf("%s\n", text);
    }
    CHECK(same);
    CHECK(has_report);
    mon_clock_clear_deterministic();
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_runner_destroy(r); /* before the console: terminal 1's console is the runner's */
    sx_console_destroy(c);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static void test_shell_errormessage_bpun(void)
{
    errormessage_bpun(false);
}

static void test_shell_errormessage_bpun_console(void)
{
    errormessage_bpun(true);
}

/* PLAN B9: an illegal instruction (140177B, nd-lang probe ERDA) on terminal 1. Lane 2 printed
 * 15B:42B and "Illegal instruction" (nd-lang docs/measurements/error-device-report-faults-lane2-2026-12-11.md). */
static void test_shell_illegal_bpun_console(void)
{
    static const FaultCase ILLEGAL = {"ILL", 0140177, "  ERROR 24 AT   1001; ILLEGAL INSTRUCTION", "15B:42B",
                                      "          Illegal instruction"};
    fault_bpun(true, &ILLEGAL);
}

typedef struct
{
    SxRunner *r;
    SxSession *s;
} ConsoleLoginArgs;

static int SDLCALL console_login_thread(void *arg)
{
    ConsoleLoginArgs *a = arg;
    a->s = sx_session_console_login(a->r, 0);
    return 0;
}

/* How long console_output_has waits before it calls the run hung. A log-in that is refused, or
 * one with no password, works out a PBKDF2-SHA256 hash of 600,000 rounds (session/password.c, the
 * same time for every answer): about 0.1 s natively, 11.6 s measured under valgrind on 2026-12-12
 * (BUGS S83), plus the 1 s delay of a first wrong attempt. 30 s was too little for that under
 * valgrind on a busy machine; the wait still ends as soon as the text is there. */
#define CONSOLE_HANG_MS 120000u

/* Wait (on the screen's change signal, at most CONSOLE_HANG_MS) until the console's bytes since
 * the start hold needle `times` times; out gets them. */
static bool console_output_has(SxConsole *c, const char *needle, int times, char *out, size_t cap)
{
    const uint64_t deadline = SDL_GetTicks() + CONSOLE_HANG_MS;
    for (;;)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        const size_t n = sx_console_output_since(c, 0, out, cap - 1u, NULL);
        out[n] = '\0';
        int found = 0;
        for (const char *p = strstr(out, needle); p != NULL; p = strstr(p + 1, needle))
        {
            found++;
        }
        if (found >= times)
        {
            return true;
        }
        if (SDL_GetTicks() >= deadline)
        {
            printf("console_output_has: no %dx \"%s\" in: %s\n", times, needle, out);
            return false;
        }
        (void)sx_console_wait_change(c, gen, 50);
    }
}

typedef struct
{
    SxRunner *r;
    SxSession *s;
    int rc;
} ReloginArgs;

static int SDLCALL relogin_thread(void *arg)
{
    ReloginArgs *a = arg;
    a->rc = sx_session_terminal_relogin(a->r, a->s);
    return 0;
}

/* A terminal window's @ prompt as lane 2 answers it (owner decisions 2026-12-13): EXIT is a
 * name looked up as a program, "EXIT CR LF NO SUCH FILE NAME; a name of 17 characters gives
 * TOO LONG PARAMETER; BACKSPACE (010) rubs out the last character; LOGOUT ends the shell with 2,
 * and the same session then waits for ESCAPE and logs in again (sx_session_terminal_relogin). */
static void test_terminal_logout_relogin(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrel") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/GUEST", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    CHECK(sx_session_line_edit(s)->backspace_deletes);
    ShellArgs sa = {c, r, s};
    SDL_Thread *shell = SDL_CreateThread(shell_thread, "shell", &sa);
    CHECK(shell != NULL);
    static char out[8192];
    shell_line(c, s, "EXIT");
    CHECK(console_output_has(c, "\"EXIT\"\r\nNO SUCH FILE NAME\r\n\r\n@", 1, out, sizeof out));
    shell_line(c, s, "LIST-REMOTE-NAMES");
    CHECK(console_output_has(c, "\"LIST-REMOTE-NAMES\"\r\nTOO LONG PARAMETER\r\n\r\n@", 1, out, sizeof out));
    shell_line(c, s, "WHO-IS-OX\bN");
    CHECK(console_output_has(c, "GUEST", 1, out, sizeof out));
    for (const char *p = "LOGOUT\r"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    int rc = -9;
    SDL_WaitThread(shell, &rc);
    CHECK(rc == 2);
    CHECK(console_output_has(c, "--EXIT--", 1, out, sizeof out));
    ReloginArgs ra = {r, s, -9};
    SDL_Thread *t = SDL_CreateThread(relogin_thread, "relogin", &ra);
    CHECK(t != NULL);
    (void)sx_console_put_key(c, 'A'); /* dropped: nothing until ESCAPE */
    (void)sx_console_put_key(c, 033);
    CHECK(console_output_has(c, "ENTER ", 1, out, sizeof out));
    for (const char *p = "GUEST\r\r"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    SDL_WaitThread(t, NULL);
    CHECK(ra.rc == 0);
    shell = SDL_CreateThread(shell_thread, "shell", &sa);
    CHECK(shell != NULL);
    shell_line(c, s, "WHO-IS-ON");
    CHECK(console_output_has(c, "GUEST", 3, out, sizeof out));
    sx_console_close(c);
    SDL_WaitThread(shell, NULL);
    sx_session_destroy(r, s);
    sx_runner_destroy(r);
    sx_console_destroy(c);
    procs_check_and_free(&procs, 0);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    (void)sx_tree_remove(dir);
}

/* Terminal 1's log-in (owner decision 2026-12-11; lane 2: nd-lang
 * docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md section 3): keys before
 * ESCAPE print nothing; ESCAPE gives CR LF, the date line, the version line, CR LF and "ENTER "; a
 * user not in USERS.JSON gets CR LF, an empty line and "ENTER " again; GUEST (no password) logs in,
 * "OK", and the session is terminal 1 as GUEST. A closed console ends the wait with NULL. */
static void test_console_login(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcli") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/GUEST", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    sx_runner_set_console(r, c);
    ConsoleLoginArgs a = {r, NULL};
    SDL_Thread *t = SDL_CreateThread(console_login_thread, "login", &a);
    CHECK(t != NULL);
    /* Keys before ESCAPE: taken and dropped, nothing printed. Wait until all are read and the
     * reader waits again (sx_console_key_waits wakes the change signal). */
    const uint64_t waits = sx_console_key_waits(c);
    for (const char *p = "AB\r"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    const uint64_t deadline = SDL_GetTicks() + 30000u;
    while ((sx_console_peek_keys(c, NULL, 0) != 0 || sx_console_key_waits(c) <= waits) &&
           SDL_GetTicks() < deadline)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        (void)sx_console_wait_change(c, sx_console_read_grid(c, grid, NULL, NULL), 50);
    }
    /* The wait for ESCAPE counts as a reader waiting: the loop above ends on it, not on its
     * 30 s (BUGS S83). */
    CHECK(sx_console_key_waits(c) > waits);
    static char out[4096];
    uint64_t total = 1;
    (void)sx_console_output_since(c, 0, out, sizeof out, &total);
    CHECK(sx_console_peek_keys(c, NULL, 0) == 0);
    CHECK(total == 0);
    (void)sx_console_put_key(c, 033);
    CHECK(console_output_has(c, "ENTER ", 1, out, sizeof out));
    CHECK(strncmp(out, "\r\n ", 3) == 0);
    CHECK(strstr(out, "\r\n SINTRAN III - VSX/500 L\r\n") != NULL);
    const size_t len = strlen(out);
    CHECK(len > 8 && strcmp(out + len - 8, "\r\nENTER ") == 0);
    CHECK(strstr(out, "AB") == NULL);
    for (const char *p = "NOBODY\r\r"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    CHECK(console_output_has(c, "ENTER ", 2, out, sizeof out));
    CHECK(strstr(out, "NOBODY\r\n") != NULL);
    /* ESCAPE at the PASSWORD question: CR LF and "ENTER " again, no log-in and no message (lane 2,
     * terminal 39 over telnet, 3 runs the same: nd-lang docs/measurements/silent-rows-2026-12-23.md;
     * ndmonlib mon_login_byte). BEL bytes lane 2 sent after a later empty RETURN at ENTER are not
     * explained and not tested. */
    for (const char *p = "GUEST\r\033"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    CHECK(console_output_has(c, "ENTER ", 3, out, sizeof out));
    CHECK(strstr(out, "GUEST\r\nPASSWORD: \r\nENTER ") != NULL);
    for (const char *p = "GUEST\r\r"; *p != '\0'; p++)
    {
        (void)sx_console_put_key(c, (uint16_t)(unsigned char)*p);
    }
    SDL_WaitThread(t, NULL);
    CHECK(a.s != NULL);
    CHECK(console_output_has(c, "OK\r\n", 1, out, sizeof out));
    ShellArgs sa = {c, r, a.s};
    SDL_Thread *shell = SDL_CreateThread(shell_thread, "shell", &sa);
    CHECK(shell != NULL);
    shell_line(c, a.s, "WHO-IS-ON");
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    (void)screen_text(c, text, sizeof text);
    const bool one = strstr(text, "===>      1  GUEST") != NULL;
    if (!one)
    {
        printf("%s\n", text);
    }
    CHECK(one);
    sx_console_close(c);
    SDL_WaitThread(shell, NULL);
    sx_session_destroy(r, a.s);
    /* A closed console: the wait for ESCAPE ends at once. */
    CHECK(sx_session_console_login(r, 0) == NULL);
    sx_runner_destroy(r);
    sx_console_destroy(c);
    procs_check_and_free(&procs, 0);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A :BPUN made as nd-lang docs/measurements/load-place-goto-2026-12-10.md section 1 makes its probe
 * files: the preamble text, '!', the block's address and word count, the words, the checksum (the
 * 16-bit sum of the words, or `checksum` when bad) and an action word 0, every word high byte first.
 * The block's five words print `letter` and end: SAA letter, SAT 1, MON 2B, MON 0B, MON 0B.
 * start: the preamble's start address after 125001B (six-digit numbers, as the reader takes them);
 * 0: no preamble. */
static int write_probe_bpun(const char *path, uint16_t address, char letter, uint16_t start,
                            bool bad_checksum)
{
    const uint16_t words[5] = {(uint16_t)(0170400u | (unsigned char)letter), 0171001u, 0153002u,
                               0153000u, 0153000u};
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    if (start != 0u)
    {
        (void)fprintf(f, "\r\n001000/\r\n000000\r\n125001\r\n%06o\r\n001000", (unsigned)start);
    }
    (void)fputc('!', f);
    uint16_t sum = 0;
    uint16_t all[10];
    size_t n = 0;
    all[n++] = address;
    all[n++] = 5u;
    for (size_t i = 0; i < 5u; i++)
    {
        all[n++] = words[i];
        sum = (uint16_t)(sum + words[i]);
    }
    all[n++] = bad_checksum ? 1u : sum;
    all[n++] = 0u;
    for (size_t i = 0; i < n; i++)
    {
        (void)fputc(all[i] >> 8, f);
        (void)fputc(all[i] & 0377u, f);
    }
    return fclose(f);
}

/* LOAD-BINARY, PLACE-BINARY and GOTO-USER work in the terminal's ND-100 memory, kept between
 * commands, with lane 2's texts and letters (nd-lang docs/measurements/load-place-goto-2026-12-10.md
 * sections 2-4; the probe files LBA, LBB, LBC, LBP, LBS of section 1): LOAD-BINARY LBA ran A from
 * 100B; PLACE-BINARY LBB printed an empty line and started nothing; GOTO-USER 200 ran B; GOTO-USER 100
 * still ran LBA's A; after LOAD-BINARY LBP (start 300B) and GOTO-USER 100 the empty answer ran from
 * 100B; LOAD-BINARY LBS (block at 100B, start 300B) ran LBP's P; LOAD-BINARY LBC printed CHECKSUM
 * ERROR and started nothing, and GOTO-USER 100 then ran its C. After the session ends (LOGOUT) a new
 * one has no GOTO-USER address of its own, and ndmonlib stops the empty answer by name. */
static void test_shell_binary_commands(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxbin") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    static const struct
    {
        const char *name;
        uint16_t address;
        char letter;
        uint16_t start;
        bool bad;
    } FILES[] = {{"LBA", 0100u, 'A', 0100u, false},
                 {"LBB", 0200u, 'B', 0200u, false},
                 {"LBC", 0100u, 'C', 0100u, true},
                 {"LBP", 0300u, 'P', 0300u, false},
                 {"LBS", 0100u, 'S', 0300u, false}};
    for (size_t i = 0; i < sizeof FILES / sizeof FILES[0]; i++)
    {
        (void)snprintf(path, sizeof path, "%s/SYSTEM/%s.BPUN", dir, FILES[i].name);
        CHECK(write_probe_bpun(path, FILES[i].address, FILES[i].letter, FILES[i].start, FILES[i].bad) == 0);
    }
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    static const char *const LINES[] = {"LOAD-BINARY LBA", "PLACE-BINARY LBB", "GOTO-USER 200",
                                        "GOTO-USER 100",   "LOAD-BINARY LBP",  "GOTO-USER 100",
                                        "GOTO-USER ,",     "LOAD-BINARY LBS",  "LOAD-BINARY LBC",
                                        "GOTO-USER 100"};
    for (size_t i = 0; i < sizeof LINES / sizeof LINES[0]; i++)
    {
        shell_line(c, s, LINES[i]);
    }
    /* Each program's MON 0B is followed by the command loop's CR LF, as after any program
     * (test_run_nd100_program). */
    static const char WANT[] = "@LOAD-BINARY LBA\r\nA\r\n"
                               "@PLACE-BINARY LBB\r\n\r\n"
                               "@GOTO-USER 200\r\nB\r\n"
                               "@GOTO-USER 100\r\nA\r\n"
                               "@LOAD-BINARY LBP\r\nP\r\n"
                               "@GOTO-USER 100\r\nA\r\n"
                               "@GOTO-USER ,\r\nA\r\n"
                               "@LOAD-BINARY LBS\r\nP\r\n"
                               "@LOAD-BINARY LBC\r\nCHECKSUM ERROR\r\n"
                               "@GOTO-USER 100\r\nC\r\n@";
    char out[2048];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out - 1, NULL);
    out[n] = '\0';
    CHECK(strcmp(out, WANT) == 0);
    if (strcmp(out, WANT) != 0)
    {
        printf("bytes:\n%s\n", out);
    }
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s); /* LOGOUT: the session and its ND-100 memory end */
    sx_console_destroy(c);

    /* A new log-in on a new session: no GOTO-USER address of this log-in (ndmonlib stops the
     * empty answer by name; lane 2's memory after a new log-in was not what the user left). */
    c = sx_console_create();
    s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    a = (ShellArgs){c, r, s};
    t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    shell_line(c, s, "GOTO-USER ,");
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(c, text, sizeof text), "GOTO-USER: not done:") != NULL);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);

    sx_runner_destroy(r);
    procs_check_and_free(&procs, 8); /* the eight starts above */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A :BPUN started by name at the @ prompt is read and started as LOAD-BINARY does it (BUGS S98;
 * ndmonlib mon_command_load_binary_path). On lane 2 LOAD-BINARY never reads the action word after
 * the checksum: ACCOUNTS-2183A, DUMPFL-2327A (action 46114B) and F32-EXTR-2232B (40100B) started;
 * TCP-SER-B0-D02, whose preamble has no 125001B, gave END OF FILE (nd-lang
 * docs/measurements/bpun-start-s98-2026-12-13.md). A bare name finding a :BPUN at all is sintranx's
 * extension (ndmonlib mon_file_set_program_bpun), not SINTRAN III's behaviour. */
static void test_shell_bpun_by_name(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxbpn") == 0);
    CHECK(write_users(dir) == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/LBA.BPUN", dir);
    CHECK(write_probe_bpun(path, 0100u, 'A', 0100u, false) == 0);
    FILE *f = fopen(path, "r+b"); /* the action word, the file's last word: DUMPFL-2327A's */
    CHECK(f != NULL && fseek(f, -2L, SEEK_END) == 0 && fputc(046114 >> 8, f) != EOF &&
          fputc(046114 & 0377, f) != EOF && fclose(f) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/LBN.BPUN", dir);
    CHECK(write_probe_bpun(path, 0100u, 'N', 0u, false) == 0); /* no preamble: no 125001B */
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    static const char *const LINES[] = {"LBA:BPUN", "LBA", "LBN:BPUN"};
    for (size_t i = 0; i < sizeof LINES / sizeof LINES[0]; i++)
    {
        shell_line(c, s, LINES[i]);
    }
    static const char WANT[] = "@LBA:BPUN\r\nA\r\n"
                               "@LBA\r\nA\r\n"
                               "@LBN:BPUN\r\n\r\nEND OF FILE\r\n\r\n@";
    char out[2048];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out - 1, NULL);
    out[n] = '\0';
    CHECK(strcmp(out, WANT) == 0);
    if (strcmp(out, WANT) != 0)
    {
        printf("bytes:\n%s\n", out);
    }
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 2); /* the two starts of LBA */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* The root's USERS.JSON as text, into buf; "" when it cannot be read. */
static const char *users_text(const char *dir, char *buf, size_t n)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/USERS.JSON", dir);
    buf[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f == NULL)
    {
        return buf;
    }
    const size_t got = fread(buf, 1, n - 1, f);
    buf[got] = '\0';
    (void)fclose(f);
    return buf;
}

/* The user commands typed at the shell by SYSTEM are carried out by ndmonlib (measured on lane 2,
 * ndmonlib mon_command_line.c): CREATE-USER adds the user to USERS.JSON with the lowest free slot
 * (1 here: SYSTEM has 0, GUEST 9), its created date and its folder, and prints nothing; LIST-USERS
 * prints USER <slot> : PACK-ONE:<name>; GIVE-USER-SPACE stops by name when USERS.JSON has no
 * "ndfs.directory_pages_unreserved" (the directory's free pages are not known); DELETE-USER of a
 * user with no pages takes the entry and the empty folder away. */
static void test_shell_user_commands(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxusc") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    char folder[600];
    (void)snprintf(folder, sizeof folder, "%s/SXNEW", dir);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    char users[4096];
    struct stat st;
    shell_line(c, s, "CREATE-USER SXNEW");
    users_text(dir, users, sizeof users);
    CHECK(strstr(users, "\"SXNEW\"") != NULL);
    CHECK(strstr(users, "\"ndfs.user_date_created\"") != NULL);
    CHECK(stat(folder, &st) == 0 && S_ISDIR(st.st_mode));
    shell_line(c, s, "CREATE-USER SXNEW");
    CHECK(strstr(screen_text(c, text, sizeof text), "USER ALREADY EXISTS") != NULL);

    shell_line(c, s, "LIST-USERS SXNEW,TERMINAL");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "USER 1 : PACK-ONE:SXNEW") != NULL);

    /* With no stored unreserved count, ndmonlib works it out from the directory's size and the
     * users' reserves, as DIRECTORY-STATISTICS does (ndmonlib 367d849, BUGS M60 and M174). This
     * test's USERS.JSON gives SYSTEM no page counts, so the count cannot be worked out and the
     * command stops by name, giving nothing. */
    shell_line(c, s, "GIVE-USER-SPACE SXNEW,10");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "GIVE-USER-SPACE: not done: the page counts of user SYSTEM are not known") !=
          NULL);
    CHECK(strstr(users_text(dir, users, sizeof users), "ndfs.pages_reserved\":10") == NULL);

    shell_line(c, s, "DELETE-USER SXNEW");
    users_text(dir, users, sizeof users);
    CHECK(strstr(users, "\"SXNEW\"") == NULL);
    CHECK(strstr(users, "\"GUEST\"") != NULL);
    CHECK(stat(folder, &st) != 0);
    shell_line(c, s, "LIST-USERS SXNEW,TERMINAL");
    screen_text(c, text, sizeof text);
    const char *at = strrchr(text, '@');
    CHECK(at != NULL && strstr(at, "PACK-ONE:SXNEW") == NULL);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Two terminals at the same time, one of each user: each lists its own user's files. */
/* One shell on a fresh kernel and core over dir, as user; runs the lines, then puts the screen
 * in text and stops everything (a restart of sintranx between two calls). */
static void restart_round(const char *dir, const char *user, const char *const *lines, char *text,
                          size_t size)
{
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, user, 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    for (size_t i = 0; lines[i] != NULL; i++)
    {
        shell_line(c, s, lines[i]);
    }
    (void)screen_text(c, text, size);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
}

/* PLAN D4: what a user set lasts past a restart of sintranx as on lane 2 (ndmonlib
 * docs/users-json.md "What lasts past a new start", nd-lang
 * docs/measurements/per-user-settings-2026-12-09.md): a friend and its access last; the access a
 * new friend gets (SET-INITIAL-FRIEND-ACCESS) is READ again after the new start.
 * A restart of sintranx is a new process (main.c starts the core once), so each round runs in a
 * child process of its own and hands its screen back in the file SCREEN.TXT of the root; a stop
 * and start of the core in one process keeps ndmonlib's system record (mon_system is set up once
 * a process), which is not a restart. */
/* The two rounds of test_settings_after_restart, by number (the child process is told 1 or 2). */
static const char *const RESTART_FIRST[] = {"SET-INITIAL-FRIEND-ACCESS RWA", "CREATE-FRIEND GUEST",
                                            NULL};
static const char *const RESTART_SECOND[] = {"LIST-FRIENDS ,TERMINAL", "DELETE-FRIEND GUEST",
                                             "CREATE-FRIEND GUEST", "LIST-FRIENDS ,TERMINAL", NULL};

int test_run_restart_child(const char *dir, const char *round)
{
    const char *const *lines = (strcmp(round, "1") == 0) ? RESTART_FIRST : RESTART_SECOND;
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SCREEN.TXT", dir);
    restart_round(dir, "SYSTEM", lines, text, sizeof text);
    FILE *f = fopen(path, "w");
    int ok = (f != NULL) && (fputs(text, f) >= 0) && g_test_failures == 0;
    if (f != NULL && fclose(f) != 0)
    {
        ok = 0;
    }
    return ok ? 0 : 1;
}

/* One round in a new process: this test program again, with --restart-round dir round
 * (test_main.c), so the same on Linux, macOS and Windows (SDL_CreateProcess; fork() is POSIX
 * only). */
static void restart_round_process(const char *dir, const char *round, char *text, size_t size)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SCREEN.TXT", dir);
    (void)unlink(path);
    const char *args[] = {g_test_argv0, "--restart-round", dir, round, NULL};
    SDL_Process *child = SDL_CreateProcess(args, false);
    CHECK(child != NULL);
    int code = -1;
    CHECK(child != NULL && SDL_WaitProcess(child, true, &code));
    CHECK(code == 0);
    if (child != NULL)
    {
        SDL_DestroyProcess(child);
    }
    text[0] = '\0';
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    if (f != NULL)
    {
        size_t n = fread(text, 1, size - 1u, f);
        text[n] = '\0';
        (void)fclose(f);
    }
    (void)unlink(path);
}

static void test_settings_after_restart(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrst") == 0);
    CHECK(write_users(dir) == 0);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    restart_round_process(dir, "1", text, sizeof text);
    restart_round_process(dir, "2", text, sizeof text);
    /* The first LIST-FRIENDS after the restart: GUEST with the RWA it was made with (kept in
     * USERS.JSON ndfs.friends). */
    const char *one = strstr(text, "@LIST-FRIENDS ,TERMINAL");
    CHECK(one != NULL);
    const char *two = (one != NULL) ? strstr(one + 1, "@LIST-FRIENDS ,TERMINAL") : NULL;
    CHECK(two != NULL);
    if (one != NULL && two != NULL)
    {
        const char *access = strstr(one, "ACCESS : READ, WRITE, APPEND");
        CHECK(access != NULL && access < two);
        /* Made again after the restart: the initial access is READ again (memory only). */
        CHECK(strstr(two, "ACCESS : READ ") != NULL || strstr(two, "ACCESS : READ\n") != NULL);
        CHECK(strstr(two, "WRITE") == NULL);
    }
    else
    {
        printf("%s\n", text);
    }
    remove_tree(dir);
}

static void test_session_users(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxusr") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    static const char *const USERS[2] = {"GUEST", "SYSTEM"};
    static const char *const FILES[2] = {"SXGUEST:DATA", "SXSYS:DATA"};
    SxConsole *c[2];
    SxSession *s[2];
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    for (int i = 0; i < 2; i++)
    {
        c[i] = sx_console_create();
        s[i] = sx_session_create(r, c[i], USERS[i], 0);
        (void)snprintf(text, sizeof text, "%s,0", FILES[i]);
        CHECK(sx_session_command(r, s[i], "CREATE-FILE", text, why, sizeof why) == 0);
    }
    for (int i = 0; i < 2; i++)
    {
        CHECK(sx_session_command(r, s[i], "LIST-FILES", ",TERMINAL", why, sizeof why) == 0);
        (void)screen_text(c[i], text, sizeof text);
        CHECK(strstr(text, FILES[i]) != NULL && strstr(text, FILES[1 - i]) == NULL);
    }
    CHECK(sx_session_create(r, c[0], NULL, 0) == NULL);
    CHECK(sx_session_create(r, c[0], "GUEST", 5) == NULL); /* no such log-in session */
    for (int i = 0; i < 2; i++)
    {
        sx_session_destroy(r, s[i]);
        sx_console_destroy(c[i]);
    }
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A kernel call that does not end until told: what holds up a terminal's end. */
typedef struct
{
    SDL_Semaphore *in;
    SDL_Semaphore *go;
} Held;

static int held_call(void *arg)
{
    const Held *h = arg;
    SDL_SignalSemaphore(h->in);
    SDL_WaitSemaphore(h->go);
    return 0;
}

typedef struct
{
    SxKernel *k;
    Held *h;
    SxRunner *r;
    SxSession *s;
} EndArgs;

static int SDLCALL held_thread(void *arg)
{
    const EndArgs *a = arg;
    return sx_kernel_call(a->k, held_call, a->h, NULL);
}

static void end_session(void *arg)
{
    const EndArgs *a = arg;
    sx_session_destroy(a->r, a->s);
}

static void end_nothing(void *arg)
{
    SDL_SignalSemaphore(arg);
}

/* A terminal whose end is held up: handing it to the reaper returns at once, another one handed
 * over later ends before it, and its place in the log-in session is given back only then. */
static void test_reaper(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrep") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    SxLogins *l = sx_logins_create();
    Procs p;
    p.w = sx_win_create();
    p.tasks = sx_tasks_create(l);
    p.t = sx_procs_create(p.w, p.tasks, l);
    sx_runner_set_procs(r, p.t);
    const uint32_t login = sx_login_start(l, "GUEST", SX_LOGIN_DESKTOP, why, sizeof why);
    SxConsole *c = sx_console_create();
    Held h = {SDL_CreateSemaphore(0), SDL_CreateSemaphore(0)};
    EndArgs a = {k, &h, r, sx_session_create(r, c, "GUEST", login)};
    CHECK(a.s != NULL && sx_login_set_ending(l, login) == 0);
    SDL_Thread *t = SDL_CreateThread(held_thread, "held", &a);
    SDL_WaitSemaphore(h.in); /* the kernel thread is busy now */
    SxReaper *reaper = sx_reaper_create();
    sx_reaper_add(reaper, end_session, &a);
    CHECK(sx_reaper_wait(reaper, 0) == 1 && sx_login_end(l, login) == -1);
    SDL_Semaphore *done = SDL_CreateSemaphore(0);
    sx_reaper_add(reaper, end_nothing, done);
    SDL_WaitSemaphore(done);
    CHECK(sx_login_end(l, login) == -1);
    SDL_SignalSemaphore(h.go);
    CHECK(sx_reaper_wait(reaper, -1) == 0);
    CHECK(sx_login_end(l, login) == 0);
    sx_reaper_destroy(reaper);
    SDL_WaitThread(t, NULL);
    SDL_DestroySemaphore(done);
    SDL_DestroySemaphore(h.in);
    SDL_DestroySemaphore(h.go);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    sx_procs_destroy(p.t);
    sx_tasks_destroy(p.tasks);
    sx_win_destroy(p.w);
    sx_logins_destroy(l);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A machine whose programs reserve the input part of device 42 plus the digit their name starts
 * with, as MON 122B does, and end. */
static SxClaim reserver_claims(void *state, const char *path)
{
    (void)state;
    return (strstr(path, ".RES") != NULL) ? SX_CLAIM_TYPE : SX_CLAIM_NO;
}

static void *reserver_up(SxKernel *k, char *why, size_t whyn)
{
    (void)k;
    (void)why;
    (void)whyn;
    static int state;
    return &state;
}

static void reserver_down(void *state)
{
    (void)state;
}

static int reserve_call(void *arg)
{
    const SxProgram *p = arg;
    const char *name = sx_path_base(p->path);
    MonSession *before = mon_session_serve(p->mon);
    const int rc = mon_reserve_device(42u + (uint32_t)(name[0] - '0'), 0, false);
    (void)mon_session_serve(before);
    return rc;
}

static SxProgramEnd reserver_run(void *state, SxProgram *p, char *msg, size_t msgn)
{
    (void)state;
    int rc = -1;
    CHECK(sx_kernel_call(p->kernel, reserve_call, p, &rc) == 0 && rc == 0);
    msg[0] = (msgn > 0) ? '\0' : msg[0];
    return SX_END_ENDED;
}

static void reserver_stop(SxProgram *p)
{
    (void)p;
}

static int device_reserved_call(void *arg)
{
    const uint32_t *device = arg;
    return mon_is_device_reserved(*device, 0) ? 1 : 0;
}

static bool device_reserved(SxKernel *k, uint32_t device)
{
    int res = -1;
    CHECK(sx_kernel_call(k, device_reserved_call, &device, &res) == 0);
    return res == 1;
}

/* The log-out of one session gives back what its terminals reserved, and nothing else's; a
 * program's end gives nothing back (ND-60.132.03: a reservation is kept until log-out). */
static void test_logout_reservations(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxres") == 0);
    CHECK(write_users(dir) == 0);
    char path[2][600];
    for (int i = 0; i < 2; i++)
    {
        (void)snprintf(path[i], sizeof path[i], "%s/%d.RES", dir, i);
    }
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs p;
    SxLogins *l = sx_logins_create();
    p.w = sx_win_create();
    p.tasks = sx_tasks_create(l);
    p.t = sx_procs_create(p.w, p.tasks, l);
    sx_runner_set_procs(r, p.t);
    static const SxSubsystem RESERVER = {.name = "RESERVER",
                                         .places = 1,
                                         .claims = reserver_claims,
                                         .bring_up = reserver_up,
                                         .take_down = reserver_down,
                                         .run = reserver_run,
                                         .stop = reserver_stop};
    CHECK(sx_subsystems_add(sx_runner_subsystems(r), &RESERVER, why, sizeof why) == 0);
    SxConsole *c = sx_console_create();
    SxSession *s[2];
    const char *const users[2] = {"GUEST", "SYSTEM"};
    uint32_t login[2];
    for (int i = 0; i < 2; i++)
    {
        login[i] = sx_login_start(l, users[i], SX_LOGIN_SSH, why, sizeof why);
        s[i] = sx_session_create(r, c, users[i], login[i]);
        char msg[256] = "";
        CHECK(sx_run_program(r, s[i], path[i], "", msg, sizeof msg) == 0);
        if (msg[0] != '\0')
        {
            printf("%s\n", msg);
        }
    }
    CHECK(device_reserved(k, 42) && device_reserved(k, 43));
    CHECK(sx_login_set_ending(l, login[0]) == 0);
    sx_session_destroy(r, s[0]);
    CHECK(sx_login_end(l, login[0]) == 0);
    CHECK(!device_reserved(k, 42) && device_reserved(k, 43));
    sx_session_destroy(r, s[1]);
    CHECK(!device_reserved(k, 43));
    sx_console_destroy(c);
    sx_runner_destroy(r);
    sx_procs_destroy(p.t);
    sx_tasks_destroy(p.tasks);
    sx_win_destroy(p.w);
    sx_logins_destroy(l);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* An ND-100 program reading the keyboard waits for its own window and gets the key typed there
 * (BUGS S11: it stopped with "this shell has no terminal input" before nd100x 0342132). */
static void test_nd100_reads_keyboard(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/ECHOPROG.BPUN", dir);
    CHECK(write_bpun(path, ECHO_PROGRAM,
                     (uint16_t)(sizeof ECHO_PROGRAM / sizeof ECHO_PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    /* The line; then, once the program's '?' is on the screen (it is reading the keyboard now,
     * with nothing typed: the case S11 stopped), the key. No RETURN after it: that would be a
     * second command line, and its result would be read here. */
    static const char keys[] = "echoprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* The key is typed only once the program's read is blocked waiting for one (counted by
     * the console): a key typed earlier is found at once and the wait S11 broke never runs. */
    const uint64_t waits_before = sx_console_key_waits(c);
    bool prompted = false;
    for (int i = 0; i < 500 && !prompted; i++)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        prompted = (grid[1][0] == '?') && (sx_console_key_waits(c) > waits_before);
        if (!prompted)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    CHECK(prompted);
    /* The program waits for its key: the shell is still in the line (BUGS S51: the MCP tool
     * run types its line only once this is false). */
    SxLineResult res;
    sx_session_result(s, &res);
    CHECK(res.in_line);
    CHECK(res.lines == 0);
    CHECK(sx_console_put_key(c, 'Q') == 0);
    for (int i = 0; i < 500; i++)
    {
        sx_session_result(s, &res);
        if (res.lines > 0)
        {
            break;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    screen_text(c, text, sizeof text);
    CHECK(res.ran_program && res.program_ok);
    CHECK(!res.in_line);
    /* Row 2: the prompt, the terminal's echo of the key, then the program's own copy of it. */
    CHECK(strncmp(text + SX_CONSOLE_COLS + 1, "?QQ", 3) == 0);
    if (!res.program_ok)
    {
        printf("stop: %s\n%s\n", res.text, text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Reads a whole small file into buf (NUL-ended); its length, or -1. */
static long read_small_file(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return -1;
    }
    const size_t got = fread(buf, 1, n - 1, f);
    buf[got] = '\0';
    (void)fclose(f);
    return (long)got;
}

/* The monitor-call log of a run: switched on for the session, OKPROG writes one file in
 * <root>/MON-LOG with each call (2B twice, 0B) and its registers; typed at the shell as
 * MON-LOG <program>, only that run is logged. Off, no file. */
static void test_mon_log(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/OKPROG.BPUN", dir);
    CHECK(write_bpun(path, PROGRAM, (uint16_t)(sizeof PROGRAM / sizeof PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    char msg[1024] = "";
    char logpath[1024] = "";
    static char text[16384];

    /* off: no file */
    CHECK(sx_run_program(r, s, path, "", msg, sizeof msg) == 0);
    CHECK(sx_session_mon_log_path(s, logpath, sizeof logpath) == -1);

    sx_session_set_mon_log(s, true);
    CHECK(sx_run_program(r, s, path, "", msg, sizeof msg) == 0);
    CHECK(sx_session_mon_log_path(s, logpath, sizeof logpath) == 0);
    char folder[700];
    (void)snprintf(folder, sizeof folder, "%s/MON-LOG/", dir);
    CHECK(strncmp(logpath, folder, strlen(folder)) == 0);
    CHECK(read_small_file(logpath, text, sizeof text) > 0);
    CHECK(strstr(text, "#1 ND-100 MON 2B ") != NULL);
    CHECK(strstr(text, "  in     A=000117B D=") != NULL); /* 'O' in A */
    CHECK(strstr(text, "#2 ND-100 MON 2B ") != NULL);
    CHECK(strstr(text, "#3 ND-100 MON 0B ") != NULL);
    CHECK(strstr(text, "OKPROG") != NULL);           /* the header names the program */
    if (strstr(text, "#3 ND-100 MON 0B ") == NULL)
    {
        printf("log %s:\n%s\n", logpath, text);
    }
    sx_session_set_mon_log(s, false);

    /* MON-LOG typed before the program at the shell: that run only */
    SxConsole *c2 = sx_console_create();
    SxSession *s2 = sx_session_create(r, c2, "SYSTEM", 0);
    ShellArgs a = {c2, r, s2};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    shell_line(c2, s2, "mon-log okprog:bpun");
    SxLineResult res;
    sx_session_result(s2, &res);
    CHECK(res.ran_program && res.program_ok);
    char second[1024] = "";
    const bool second_logged = sx_session_mon_log_path(s2, second, sizeof second) == 0;
    CHECK(second_logged);
    if (!second_logged)
    {
        printf("no log for the run typed at the shell:\n%s\n", screen_text(c2, text, sizeof text));
    }
    CHECK(read_small_file(second, text, sizeof text) > 0);
    CHECK(strstr(text, "#3 ND-100 MON 0B ") != NULL);
    shell_line(c2, s2, "okprog:bpun"); /* not logged: the path stays the first run's */
    char third[1024] = "";
    CHECK(sx_session_mon_log_path(s2, third, sizeof third) == 0);
    CHECK(strcmp(second, third) == 0);
    sx_console_close(c2);
    SDL_WaitThread(t, NULL);

    sx_session_destroy(r, s2);
    sx_console_destroy(c2);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 4);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* A program waiting for a key ends when it is stopped (window closed, MCP terminal_close):
 * the console wait is woken (sx_console_wake), the run library sees the stop flag. */
static void test_nd100_abort_while_waiting(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/ECHOPROG.BPUN", dir);
    CHECK(write_bpun(path, ECHO_PROGRAM,
                     (uint16_t)(sizeof ECHO_PROGRAM / sizeof ECHO_PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    /* The line; then, once the program's '?' is on the screen (it is reading the keyboard now,
     * with nothing typed: the case S11 stopped), the key. No RETURN after it: that would be a
     * second command line, and its result would be read here. */
    static const char keys[] = "echoprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* The key is typed only once the program's read is blocked waiting for one (counted by
     * the console): a key typed earlier is found at once and the wait S11 broke never runs. */
    const uint64_t waits_before = sx_console_key_waits(c);
    bool prompted = false;
    for (int i = 0; i < 500 && !prompted; i++)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        prompted = (grid[1][0] == '?') && (sx_console_key_waits(c) > waits_before);
        if (!prompted)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    CHECK(prompted);
    /* While it runs it has a record: the first number of the table. */
    SxProcInfo info;
    memset(&info, 0, sizeof info);
    CHECK(sx_proc_info(procs.t, 1, &info) == 0);
    char doing[64];
    sx_program_doing(sx_runner_subsystems(r), 1, doing, sizeof doing);
    CHECK(info.state == SX_PROC_RUNNING && strcmp(doing, "reading the keyboard") == 0);
    const bool named = strcmp(info.name, "ECHOPROG.BPUN") == 0 && strcmp(info.user, "SYSTEM") == 0;
    CHECK(named);
    if (!named)
    {
        printf("record: name '%s' user '%s'\n", info.name, info.user);
    }
    /* The first terminal of the system's list (ndmonlib mon_system_set_terminals). */
    CHECK(info.machine == SX_MACHINE_ND100 && info.session == 0 && info.terminal == 1);
    CHECK(sx_procs_count(procs.t) == 1);
    /* No key: the program is stopped while it waits (S6: the wait is on its own thread). */
    sx_session_abort(s);
    SxLineResult res;
    for (int i = 0; i < 500; i++)
    {
        sx_session_result(s, &res);
        if (res.lines > 0)
        {
            break;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
    /* The line ends with the program stopped, before any key and before the window closes. */
    CHECK(res.lines > 0);
    CHECK(res.ran_program && !res.program_ok);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* ESCAPE while the program runs and makes no monitor call: a user break with the address where it
 * ran, as SINTRAN III VSX/500 L prints it. Lane 2, nd-lang probe UBRK (a JMP to itself at 4B,
 * ESCAPE typed while it looped): "USER BREAK AT       4B" and the @ (sintranx PLAN H19 rest,
 * 2026-12-11). Here the JMP to itself is at 1000B. Before: the shell printed "aborted". */
static void test_nd100_user_break_running(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/SPIN.BPUN", dir);
    static const uint16_t SPIN[] = {0124000}; /* JMP * */
    CHECK(write_bpun(path, SPIN, 1) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    static const char keys[] = "spin:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* ESCAPE once the program is in the process table (it runs). */
    const uint64_t deadline = SDL_GetTicks() + 20000u;
    while (sx_procs_count(procs.t) == 0 && SDL_GetTicks() < deadline)
    {
        SDL_Delay(10);
    }
    CHECK(sx_procs_count(procs.t) == 1);
    CHECK(sx_console_put_key(c, 033) == 0);

    static const char text[] = "USER BREAK AT    1000B";
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    int row = -1;
    bool prompt_after = false;
    for (int i = 0; i < 500 && !prompt_after; i++)
    {
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        row = -1;
        for (int y = 0; y < SX_CONSOLE_ROWS && row < 0; y++)
        {
            if (strncmp(grid[y], text, sizeof text - 1) == 0)
            {
                row = y;
            }
        }
        prompt_after = (row >= 0) && (row + 1 < SX_CONSOLE_ROWS) && (grid[row + 1][0] == '@');
        if (!prompt_after)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    if (!prompt_after)
    {
        for (int y = 0; y < 6; y++)
        {
            printf("  row %d: %.80s\n", y, grid[y]);
        }
    }
    CHECK(row == 2); /* row 0 the command, 1 empty: the CR LF before the text */
    CHECK(prompt_after);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* ESCAPE while the program computes closes its files, the scratch file not (ndmonlib BUGS M162). Lane 2, nd-lang
 * probe MPEJ (2026-12-18): OPEN of its own file with T 3 (MON 50), then a JMP to itself; ESCAPE gave the user
 * break (USER BREAK AT 17B), and LIST-OPEN-FILES,, at @ then listed only the scratch file. Here the program opens
 * (SYSTEM)QQ:DATA the same way and loops; after ESCAPE, LIST-OPEN-FILES,, must not list it. Before: poll_break
 * ended the run without ndmonlib, and the file stayed open (this test failed). */
static void test_nd100_user_break_running_files(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/QQ.DATA", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fclose(f);
    }
    (void)snprintf(path, sizeof path, "%s/SYSTEM/SPINF.BPUN", dir);
    static const uint16_t SPINF[] = {
        0054006, /* 1000 LDX *+6   X = 1010B, the name */
        0044006, /* 1001 LDA *+6   A = 1012B, the type */
        0171003, /* 1002 SAT 3     T 3, as MPEH and UE-MEMAIN-C03 open */
        0153050, /* 1003 MON 50    OPEN */
        0124000, /* 1004 JMP *     the error return: loop */
        0124000, /* 1005 JMP *     the skip return: loop, the file open */
        0001010, /* 1006 */
        0001012, /* 1007 */
        0050521, /* 1010 'QQ' */
        0023400, /* 1011 "'" */
        0042101, /* 1012 'DA' */
        0052101, /* 1013 'TA' */
        0023400, /* 1014 "'" */
    };
    CHECK(write_bpun(path, SPINF, SDL_arraysize(SPINF)) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    SxLineResult before;
    sx_session_result(s, &before);
    static const char keys[] = "spinf:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    const uint64_t deadline = SDL_GetTicks() + 20000u;
    while (sx_procs_count(procs.t) == 0 && SDL_GetTicks() < deadline)
    {
        SDL_Delay(10);
    }
    CHECK(sx_procs_count(procs.t) == 1);
    SDL_Delay(200); /* past the OPEN, into the loop */
    CHECK(sx_console_put_key(c, 033) == 0);
    for (;;)
    {
        SxLineResult now;
        sx_session_result(s, &now);
        if (now.lines > before.lines || SDL_GetTicks() >= deadline + 20000u)
        {
            break;
        }
        SDL_Delay(10);
    }
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(c, text, sizeof text), "USER BREAK AT    1005B") != NULL);

    shell_line(c, s, "LIST-OPEN-FILES,,");
    screen_text(c, text, sizeof text);
    /* The scratch file stays, also when another test's session ran before in this process (BUGS S107, ndmonlib
     * 70bba03: before, this session then had no scratch file). */
    const char *list = strstr(text, "@LIST-OPEN-FILES,,");
    const bool scratch = list != NULL && strstr(list, "FILE NUMBER 000100 : (PACK-ONE:SCRATCH)SCRATCH01:DATA;1") != NULL;
    const bool closed = list != NULL && strstr(list, "QQ:DATA") == NULL;
    CHECK(scratch);
    CHECK(closed);
    if (!scratch || !closed)
    {
        printf("%s\n", text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* PLAN H20 (3): a program that writes a NUL byte to its terminal. SINTRAN III VSX/500 L sends no
 * NUL to the terminal: lane 2, SIMPLE-MAIN:PROG on user LANE2 (2026-12-11), gave MON 2B with A 0
 * before each of the 20 characters of "NO SUCH SEGMENT NAME" (each the skip return); the console
 * card was written the 20 characters and not one byte 0 (nd100x ND100X_INPUT_TRACE, every byte
 * written to the card in the run). Here: MON 2 with A 0, then with A 130B (X), then MON 0. */
static void test_nd100_nul_not_written(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/NULOUT.BPUN", dir);
    static const uint16_t NULOUT[] = {
        0171001, /* SAT 1 */
        0170400, /* SAA 0 */
        0153002, /* MON 2 */
        0124001, /* JMP *+1 (the error return goes on too) */
        0170530, /* SAA 130B */
        0153002, /* MON 2 */
        0124001, /* JMP *+1 */
        0153000, /* MON 0 */
    };
    CHECK(write_bpun(path, NULOUT, (uint16_t)(sizeof NULOUT / sizeof NULOUT[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    static const char keys[] = "nulout:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* The line ends: its result counts it. */
    SxLineResult res;
    memset(&res, 0, sizeof res);
    const uint64_t deadline = SDL_GetTicks() + 20000u;
    while (SDL_GetTicks() < deadline)
    {
        sx_session_result(s, &res);
        if (res.lines > 0)
        {
            break;
        }
        SDL_Delay(10);
    }
    CHECK(res.lines > 0 && res.ran_program);
    static char out[4096];
    const size_t n = sx_console_output_since(c, 0, out, sizeof out, NULL);
    size_t nuls = 0;
    size_t xs = 0;
    for (size_t i = 0; i < n; i++)
    {
        nuls += (out[i] == 0) ? 1u : 0u;
        xs += ((out[i] & 0x7F) == 0130) ? 1u : 0u;
    }
    CHECK(xs == 1);
    CHECK(nuls == 0);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* BUGS S61: ESCAPE while the program waits in 1B is a user break, not a stop. SINTRAN III prints
 * CR LF, USER BREAK AT, the address of the MON right-aligned in 8 characters straight after AT,
 * B, CR LF, then the prompt (nd-lang docs/measurements/terminal-settings-program-end-2026-12-07.md:
 * MON 1 at 1B gave "USER BREAK AT       1B"; nd100-calling-forms-batch4-2026-12-09.md: MON 134B
 * gave "USER BREAK AT      12B"). ECHO_PROGRAM's MON 1 is at 001005B. */
static void test_nd100_user_break(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/ECHOPROG.BPUN", dir);
    CHECK(write_bpun(path, ECHO_PROGRAM,
                     (uint16_t)(sizeof ECHO_PROGRAM / sizeof ECHO_PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    static const char keys[] = "echoprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* ESCAPE only once the program's 1B waits for a key (as test_nd100_abort_while_waiting). */
    const uint64_t waits_before = sx_console_key_waits(c);
    static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
    bool prompted = false;
    for (int i = 0; i < 500 && !prompted; i++)
    {
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        prompted = (grid[1][0] == '?') && (sx_console_key_waits(c) > waits_before);
        if (!prompted)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    CHECK(prompted);
    CHECK(sx_console_put_key(c, 033) == 0);

    /* The text, then the prompt on the line after it. */
    static const char text[] = "USER BREAK AT    1005B";
    int row = -1;
    bool prompt_after = false;
    for (int i = 0; i < 500 && !prompt_after; i++)
    {
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        row = -1;
        for (int y = 0; y < SX_CONSOLE_ROWS && row < 0; y++)
        {
            if (strncmp(grid[y], text, sizeof text - 1) == 0)
            {
                row = y;
            }
        }
        prompt_after = (row >= 0) && (row + 1 < SX_CONSOLE_ROWS) && (grid[row + 1][0] == '@');
        if (!prompt_after)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    if (row < 0)
    {
        for (int y = 0; y < 6; y++)
        {
            printf("  row %d: %.80s\n", y, grid[y]);
        }
    }
    CHECK(row == 2); /* row 0 the command, 1 the program's ?: the CR LF before the text ends that line */
    CHECK(prompt_after);
    /* Nothing else on the text's line: no stop notice, no dump. */
    bool rest_blank = true;
    for (int x = (int)sizeof text - 1; row >= 0 && x < SX_CONSOLE_COLS; x++)
    {
        rest_blank = rest_blank && (grid[row][x] == ' ' || grid[row][x] == '\0');
    }
    CHECK(rest_blank);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static int capitals_on_call(void *arg)
{
    (void)arg;
    mon_set_terminal_mode(1u, 1); /* 52B bit 0 on the own terminal */
    return 0;
}

static int capitals_off_call(void *arg)
{
    (void)arg;
    mon_set_terminal_mode(1u, 0);
    return 0;
}

/* BUGS S26, PLAN C5: a letter typed while 52B bit 0 is on is a capital when it is typed, as SINTRAN
 * III turns it (nd-lang probe GTOX, lane 2: keys typed while the mode was set came as capitals after
 * it was cleared; keys typed before it was set came as typed). The key in the console's queue is
 * the one a later read gets (converts_when_typed: ndmonlib does not turn it again). */
static void test_capital_when_typed(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcap") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    CHECK(sx_console_put_key(c, 'a') == 0); /* before the mode: as typed */
    CHECK(sx_session_kernel_call(r, s, capitals_on_call, NULL, NULL) == 0);
    CHECK(sx_console_put_key(c, 'b') == 0);  /* while it is on: a capital */
    CHECK(sx_console_put_key(c, '{') == 0);  /* 173B: 133B, as ndmonlib turns 141B-175B */
    CHECK(sx_console_put_key(c, '~') == 0);  /* 176B: as typed */
    CHECK(sx_console_put_key(c, 033) == 0);  /* the escape character, as typed */
    CHECK(sx_session_kernel_call(r, s, capitals_off_call, NULL, NULL) == 0);
    CHECK(sx_console_put_key(c, 'c') == 0); /* after it: as typed */
    uint16_t keys[8] = {0};
    CHECK(sx_console_peek_keys(c, keys, 8) == 6);
    CHECK(keys[0] == 'a' && keys[1] == 'B' && keys[2] == '[' && keys[3] == '~' && keys[4] == 033 &&
          keys[5] == 'c');
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* 323B SegmentNo 0 from a real ND-100 run (SPLRE_PROGRAM): the call goes through nd100x's
 * glue (nd100x_ndmon.c glue_call), which gives ndmonlib the swap-write, page-back and
 * page-table-read helpers, so it comes back at P+1 and the program goes on to print K. */
static void test_nd100_323B_segment0(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/SPLRE.BPUN", dir);
    CHECK(write_bpun(path, SPLRE_PROGRAM, (uint16_t)SDL_arraysize(SPLRE_PROGRAM)) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    char msg[1024] = "";
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    const int rc = sx_run_program(r, s, path, "", msg, sizeof msg);
    if (rc != 0)
    {
        printf("run: %s\n", msg);
    }
    CHECK(rc == 0);
    CHECK(strncmp(screen_text(c, text, sizeof text), "K", 1) == 0);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* BUGS S12: the byte a program reads has even parity in bit 7 ('C' 103B -> 303B, lane 2). */
static void test_nd100_key_parity(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrun") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/PARPROG.BPUN", dir);
    CHECK(write_bpun(path, PARITY_PROGRAM,
                     (uint16_t)(sizeof PARITY_PROGRAM / sizeof PARITY_PROGRAM[0])) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(k != NULL);
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);

    /* The line; then, once the program's '?' is on the screen (it is reading the keyboard now,
     * with nothing typed: the case S11 stopped), the key. No RETURN after it: that would be a
     * second command line, and its result would be read here. */
    static const char keys[] = "parprog:bpun\r";
    for (size_t i = 0; i + 1 < sizeof keys; i++)
    {
        CHECK(sx_console_put_key(c, (uint16_t)(unsigned char)keys[i]) == 0);
    }
    /* The key is typed only once the program's read is blocked waiting for one (counted by
     * the console): a key typed earlier is found at once and the wait S11 broke never runs. */
    const uint64_t waits_before = sx_console_key_waits(c);
    bool prompted = false;
    for (int i = 0; i < 500 && !prompted; i++)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        prompted = (grid[1][0] == '?') && (sx_console_key_waits(c) > waits_before);
        if (!prompted)
        {
            (void)sx_console_wait_change(c, gen, 20);
        }
    }
    CHECK(prompted);
    CHECK(sx_console_put_key(c, 'C') == 0);
    SxLineResult res;
    for (int i = 0; i < 500; i++)
    {
        sx_session_result(s, &res);
        if (res.lines > 0)
        {
            break;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    screen_text(c, text, sizeof text);
    CHECK(res.ran_program && res.program_ok);
        CHECK(text[SX_CONSOLE_COLS + 1 + 2] == '1'); /* col 0 '?', col 1 the echo, col 2 */
    if (!res.program_ok)
    {
        printf("stop: %s\n%s\n", res.text, text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static int terminal_no_call(void *arg)
{
    (void)arg;
    return (int)mon_session()->terminal_no;
}

static int terminal_type_call(void *arg)
{
    (void)arg;
    return (int)mon_get_terminal_type(1u);
}

/* The terminal numbers are SINTRAN's logical device numbers from the system's list (lane-2 pack:
 * 1, 44B, 45B, ...; ndmonlib mon_system_set_terminals): the first window is terminal 1, since
 * nobody sits at ndmonlib's console session (mon_session_remove(NULL) after mon_init). Output a
 * program sends to another terminal goes to that terminal's window (sx_runner_terminal_output);
 * a terminal with no window drops it. */
static void test_terminal_numbers(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtno") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    static const int WANT[3] = {1, 044, 045};
    SxConsole *c[3];
    SxSession *s[3];
    for (int i = 0; i < 3; i++)
    {
        c[i] = sx_console_create();
        s[i] = sx_session_create(r, c[i], "GUEST", 0);
        CHECK(s[i] != NULL);
        int no = -1;
        CHECK(sx_session_kernel_call(r, s[i], terminal_no_call, NULL, &no) == 0);
        CHECK(no == WANT[i]);
        if (no != WANT[i])
        {
            printf("session %d: terminal %o, wanted %o\n", i, (unsigned)no, (unsigned)WANT[i]);
        }
    }
    /* A window's terminal type: set per session, read back where MON 16B reads it. */
    int type = -1;
    CHECK(sx_session_set_terminal_type(r, s[0], 93) == 0);
    CHECK(sx_session_set_terminal_type(r, s[1], 6) == 0);
    CHECK(sx_session_kernel_call(r, s[0], terminal_type_call, NULL, &type) == 0 && type == 93);
    CHECK(sx_session_kernel_call(r, s[1], terminal_type_call, NULL, &type) == 0 && type == 6);
    /* A terminal window: 103, TDV 2200/9S 25 ND-NOTIS (owner, 2026-12-03). */
    CHECK(sx_session_set_window_type(r, s[2]) == 0);
    CHECK(sx_session_kernel_call(r, s[2], terminal_type_call, NULL, &type) == 0 && type == 103);
    static const uint8_t HI[2] = {'H', 'I'};
    sx_runner_terminal_output(r, 044, HI, sizeof HI);
    sx_runner_terminal_output(r, 047, HI, sizeof HI); /* nobody has terminal 47B: dropped */
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(c[1], text, sizeof text), "HI") != NULL);
    CHECK(strstr(screen_text(c[0], text, sizeof text), "HI") == NULL);
    CHECK(strstr(screen_text(c[2], text, sizeof text), "HI") == NULL);
    for (int i = 0; i < 3; i++)
    {
        sx_session_destroy(r, s[i]);
        sx_console_destroy(c[i]);
    }
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Terminal 1 kept as the console (sx_runner_set_console, owner 2026-12-10): the windows get the
 * lane-2 list's next numbers (44B, 45B), terminal 1 only the console session, and terminal 1's
 * bytes go to the kept console while no session has terminal 1. */
static void test_console_terminal(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxcon") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *console1 = sx_console_create();
    CHECK(sx_session_create_console(r, "SYSTEM", 0) == NULL); /* no console set yet */
    sx_runner_set_console(r, console1);
    CHECK(sx_runner_console(r) == console1);
    static const uint8_t HI[2] = {'H', 'I'};
    sx_runner_terminal_output(NULL, SX_CONSOLE_TERMINAL, HI, sizeof HI); /* nobody on 1 yet */
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(console1, text, sizeof text), "HI") != NULL);
    static const int WANT[2] = {044, 045};
    SxConsole *c[2];
    SxSession *s[2];
    for (int i = 0; i < 2; i++)
    {
        c[i] = sx_console_create();
        s[i] = sx_session_create(r, c[i], "GUEST", 0);
        CHECK(s[i] != NULL);
        int no = -1;
        CHECK(sx_session_kernel_call(r, s[i], terminal_no_call, NULL, &no) == 0);
        CHECK(no == WANT[i]);
    }
    SxSession *con = sx_session_create_console(r, "SYSTEM", 0);
    CHECK(con != NULL);
    int no = -1;
    CHECK(sx_session_kernel_call(r, con, terminal_no_call, NULL, &no) == 0 && no == 1);
    CHECK(sx_session_create_console(r, "SYSTEM", 0) == NULL); /* terminal 1 is taken */
    sx_session_destroy(r, con);
    /* Off again: terminal 1 is free for the next console session, never for a window. */
    SxConsole *c3 = sx_console_create();
    SxSession *s3 = sx_session_create(r, c3, "GUEST", 0);
    CHECK(s3 != NULL);
    CHECK(sx_session_kernel_call(r, s3, terminal_no_call, NULL, &no) == 0 && no == 046);
    con = sx_session_create_console(r, "SYSTEM", 0);
    CHECK(con != NULL);
    sx_session_destroy(r, con);
    sx_session_destroy(r, s3);
    sx_console_destroy(c3);
    for (int i = 0; i < 2; i++)
    {
        sx_session_destroy(r, s[i]);
        sx_console_destroy(c[i]);
    }
    sx_runner_destroy(r);
    sx_console_destroy(console1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static int report_set_call(void *arg)
{
    mon_error_report_set((const char *)arg);
    return 0;
}

/* The error device's report of a program that did not run on terminal 1 goes to terminal 1, the console, and not
 * to the program's own terminal (the owner's answer to question 41, 2026-12-22). Lane 2: 65B from a program on
 * terminal 39 printed only its text on terminal 39, and the console got the block with BAK02.10B (probe QERB,
 * new-planc docs/measurements/test-system-layout-2026-12-13.md, question 41). Before, sintranx printed it nowhere
 * (BUGS S75). Here: a window session leaves a report; it is not given to that session, and terminal 1's console
 * shows it. */
static void test_error_report_to_console(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxerd") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *console1 = sx_console_create();
    sx_runner_set_console(r, console1);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    static const char BLOCK[] = "\r\nERROR   * 15B:35B * 2026-12-22 20:00:00 * BAK02.10B\r\n";
    int rc = -1;
    CHECK(sx_session_kernel_call(r, s, report_set_call, (void *)BLOCK, &rc) == 0 && rc == 0);
    char out[256];
    CHECK(sx_session_take_mon_report(r, s, out, sizeof out) != 0); /* not for the window */
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(console1, text, sizeof text), "BAK02.10B") !=
          NULL); /* the console has it */
    CHECK(strstr(screen_text(c, text, sizeof text), "BAK02") == NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    sx_console_destroy(console1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static int error_device_put_call(void *arg)
{
    MonContext ctx;
    memset(&ctx, 0, sizeof ctx);
    const char *text = arg;
    return (int)mon_terminal_put_other(&ctx, 2u, (const uint8_t *)text, strlen(text));
}

/* MON 2B and its kin to device 2, the error device, from a program on another terminal go to terminal 1 (ndmonlib
 * mon_terminal_put_other). Lane 2 showed XBU0001R's error text and ZSB0001's " ZSB0001> Error in read" (23 MON 2B
 * to device 2) on its console (application lane, ~/app-ue/logs-53-ZSB0001). Here: a window that took terminal 1
 * because no console was set, and a second window on terminal 44B; the second one's device-2 bytes show in the
 * first window, and not in its own. Then the same with a console set and no session on terminal 1: the console's
 * kept screen gets them. */
static void test_error_device_to_terminal1(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxed2") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c1 = sx_console_create();
    SxSession *s1 = sx_session_create(r, c1, "SYSTEM", 0);
    SxConsole *c2 = sx_console_create();
    SxSession *s2 = sx_session_create(r, c2, "GUEST", 0);
    CHECK(s1 != NULL && s2 != NULL);
    int no = -1;
    CHECK(sx_session_kernel_call(r, s1, terminal_no_call, NULL, &no) == 0 && no == 1);
    CHECK(sx_session_kernel_call(r, s2, terminal_no_call, NULL, &no) == 0 && no == 044);
    int rc = -1;
    CHECK(sx_session_kernel_call(r, s2, error_device_put_call, (void *)" ZSB0001> Error in read",
                                 &rc) == 0);
    CHECK(rc == (int)MON_OUT_DONE);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(strstr(screen_text(c1, text, sizeof text), "ZSB0001> Error in read") != NULL);
    CHECK(strstr(screen_text(c2, text, sizeof text), "ZSB0001") == NULL);
    sx_session_destroy(r, s1);
    sx_console_destroy(c1);
    SxConsole *console1 = sx_console_create();
    sx_runner_set_console(r, console1);
    CHECK(sx_session_kernel_call(r, s2, error_device_put_call, (void *)"XBU0001R ERROR", &rc) == 0);
    CHECK(strstr(screen_text(console1, text, sizeof text), "XBU0001R ERROR") != NULL);
    sx_session_destroy(r, s2);
    sx_console_destroy(c2);
    sx_runner_destroy(r);
    sx_console_destroy(console1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

static void line_room(void *ctx, const volatile int *stop)
{
    (void)ctx;
    (void)stop;
}

typedef struct
{
    SxRunner *r;
    uint16_t terminal;
} IsLineArg;

static int is_line_call(void *arg)
{
    const IsLineArg *a = arg;
    return sx_runner_terminal_is_line(a->r, a->terminal) ? 1 : 0;
}

/* sx_runner_terminal_is_line, on the kernel thread as the Terminals window asks it: the first
 * window (terminal 1) is no line, the second session (terminal 44B), made a network line with
 * sx_session_set_line, is one; a terminal no session holds and a NULL runner are not. */
static void test_terminal_is_line(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtil") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c[2];
    SxSession *s[2];
    for (int i = 0; i < 2; i++)
    {
        c[i] = sx_console_create();
        s[i] = sx_session_create(r, c[i], "GUEST", 0);
        CHECK(s[i] != NULL);
    }
    sx_session_set_line(s[1], line_room, NULL);
    static const struct
    {
        uint16_t terminal;
        int want;
    } CASES[] = {{1, 0}, {044, 1}, {045, 0}};
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++)
    {
        IsLineArg a = {r, CASES[i].terminal};
        int got = -1;
        CHECK(sx_session_kernel_call(r, s[0], is_line_call, &a, &got) == 0);
        CHECK(got == CASES[i].want);
        if (got != CASES[i].want)
        {
            printf("terminal %o: is_line %d, wanted %d\n", (unsigned)CASES[i].terminal, got,
                   CASES[i].want);
        }
    }
    CHECK(!sx_runner_terminal_is_line(NULL, 044));
    for (int i = 0; i < 2; i++)
    {
        sx_session_destroy(r, s[i]);
        sx_console_destroy(c[i]);
    }
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* The commands of the log-in at the @ prompt go through ndmonlib's command list
 * (mon_command_line.h), with its questions: WHO-IS-ON, ENTER, CHANGE-PASSWORD (its answers not
 * echoed), LOGOUT; a form ndmonlib refuses is printed as it says. */
static void test_shell_session_commands(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxses") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "WHO-IS-ON");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "===>") != NULL && strstr(text, "GUEST") != NULL);
    CHECK(strstr(text, "not in sintranx") == NULL);
    shell_line(c, s, "ENTER");
    CHECK(strstr(screen_text(c, text, sizeof text), "not in sintranx") == NULL);
    /* No password yet: the old one is empty, the new one SECRET; neither is echoed. */
    shell_line(c, s, "CHANGE-PASSWORD\r\rSECRET");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "PASSWORD") != NULL && strstr(text, "SECRET") == NULL);
    CHECK(strstr(text, "not in sintranx") == NULL && strstr(text, "not done") == NULL);
    char users[600];
    (void)snprintf(users, sizeof users, "%s/USERS.JSON", dir);
    FILE *f = fopen(users, "r");
    char json[4096] = "";
    CHECK(f != NULL);
    if (f != NULL)
    {
        json[fread(json, 1, sizeof json - 1, f)] = '\0';
        (void)fclose(f);
    }
    CHECK(strstr(json, "pbkdf2") != NULL);
    if (strstr(json, "pbkdf2") == NULL)
    {
        printf("%s\n%s\n", text, json);
    }
    shell_line(c, s, "LOGOUT");
    CHECK(strstr(screen_text(c, text, sizeof text), "--EXIT--") != NULL);
    /* The shell ends with 2 at a LOGOUT: the window's session is logged out (main.c). */
    int rc = -1;
    SDL_WaitThread(t, &rc);
    CHECK(rc == 2);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* TIME-USED after an ND-100 program: ndmonlib's CPU time needs the machine's rate
 * (mon_cpu_rate_set), which the nd100x run library sets itself at each monitor call
 * (nd100x_ndmon.c glue_call); sintranx sets none. The ND-500 line is left out for a user who has
 * not run an ND-500 program (mon_command.c mon_command_time_used). */
static void test_time_used_after_nd100(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtim") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/OK.BPUN", dir);
    CHECK(write_bpun(path, PROGRAM, (uint16_t)SDL_arraysize(PROGRAM)) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "OK:BPUN");
    SxLineResult res;
    sx_session_result(s, &res);
    CHECK(res.ran_program && res.program_ok);
    shell_line(c, s, "TIME-USED");
    screen_text(c, text, sizeof text);
    /* A program of a few instructions: 0 seconds (the rows are 80 wide, padded with spaces). */
    const bool line100 = strstr(text, " ND-100 CPU TIME USED IS    0 SECS ") != NULL;
    CHECK(line100);
    CHECK(strstr(text, " TIME LOGGED ON IS") != NULL);
    CHECK(strstr(text, "ND-500") == NULL && strstr(text, "not done") == NULL);
    if (!line100)
    {
        printf("%s\n", text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Write text to <dir>/<name>. Returns 0 on success. */
static int write_text(const char *dir, const char *name, const char *text)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    (void)fputs(text, f);
    return fclose(f);
}

/* MODE at the @ prompt: the job's lines are carried out as if typed (ndmonlib mon_mode.h); a
 * program started from the job reads the job's next bytes; a question inside the job (the OUTPUT
 * FILE: of a MODE in it) is answered by the new job file's first line; after the job the prompt reads the
 * window again. Before this, the shell printed "MODE: not in sintranx yet". */
static void test_shell_mode_job(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxmod") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/ECHOPROG.BPUN", dir);
    CHECK(write_bpun(path, ECHO_PROGRAM, (uint16_t)SDL_arraysize(ECHO_PROGRAM)) == 0);
    CHECK(write_users(dir) == 0);
    /* The outer job ends with @MODE INNER: its OUTPUT FILE: is read from the NEW file, whose first
     * line answers it (MODE 102640B switches the input before the output parameter is fetched;
     * vector Q1 of NDInsight re/command-processor/MODE-BATCH/TEST-VECTORS.md, lane 2). */
    static const char job[] = "@WHO-IS-ON\r@ECHOPROG:BPUN\rQ\r@MODE INNER\r";
    CHECK(write_text(dir, "SYSTEM/JOB.MODE", job) == 0);
    CHECK(write_text(dir, "SYSTEM/INNER.MODE", "@TERMINAL\r@CC INNER LINE\r") == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "MODE JOB,TERMINAL");
    screen_text(c, text, sizeof text);
    const bool ran = strstr(text, "not in sintranx") == NULL &&
                     strstr(text, "not carried out") == NULL && strstr(text, "===>") != NULL &&
                     strstr(text, "@ECHOPROG:BPUN") != NULL && strstr(text, "?Q") != NULL &&
                     strstr(text, "OUTPUT FILE: @TERMINAL") != NULL &&
                     strstr(text, "@CC INNER LINE") != NULL;
    CHECK(ran);
    if (!ran)
    {
        printf("%s\n", text);
    }
    /* The window again: a line typed now is carried out. */
    shell_line(c, s, "WHO-IS-ON");
    CHECK(strstr(screen_text(c, text, sizeof text), "@WHO-IS-ON ") != NULL);

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* The background termination commands after a MODE job (ndmonlib BUGS M172, mon_mode_termination_next; lane 2: nd-lang
 * probe MTRX and command file TRM3, docs/measurements/termination-handling-lane2-2026-12-20.md section 7): a job
 * that defines one and enables user break and fatal error, as the UE installer's X-COM-036:MODE does, runs it on
 * the terminal after the job's last line. sintranx S119. */
static void test_shell_mode_termination(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxtrm") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    CHECK(write_text(
              dir, "SYSTEM/TRJ.MODE",
              "@DEFINE-TERMINATION-HANDLING,B,WHO-IS-ON\r@ENABLE-TERMINATION-HANDLING,B,,,\r") ==
          0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "MODE TRJ,TERMINAL");
    screen_text(c, text, sizeof text);
    const char *enabled = strstr(text, "FATAL-ERROR TERMINATION ENABLED");
    const bool ran = enabled != NULL && strstr(enabled, "SYSTEM") != NULL &&
                     strstr(text, "not carried out") == NULL;
    CHECK(ran);
    if (!ran)
    {
        printf("%s\n", text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 0); /* no program ran */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* RT-LOADER typed at the shell: each line after it goes to ndmonlib's loader (mon_rt_loader.h)
 * until EXIT-LOADER; the texts are ndmonlib's, from lane 2 (nd-lang
 * docs/measurements/rt-loader-dialogue-2026-12-06.md, rt-brf-load-lane2-2026-12-06.md). The BRF file
 * is hand-made: three words and MAIN TPROG at the third. */
static void test_shell_rt_loader(void)
{
    static const uint8_t brf[] = {
        017,                         /* BEG */
        001, 0000, 0001,             /* LF 1 */
        001, 0000, 0002,             /* LF 2 */
        014, 0x14, 0x41, 0x23, 0xC7, /* MAIN TPROG (4-byte six-bit symbol) */
        001, 0000, 0003,             /* LF 3 */
        021, 0x00, 0x00,             /* END and its checksum, filled in below */
        023,                         /* EOF */
    };
    uint8_t file[sizeof brf];
    memcpy(file, brf, sizeof brf);
    const unsigned sum = 017u + 001u + 1u + 001u + 2u + 014u + 0x1441u + 0x23C7u + 001u + 3u + 021u;
    file[sizeof file - 3] = (uint8_t)(((0u - sum) >> 8) & 0xFFu);
    file[sizeof file - 2] = (uint8_t)((0u - sum) & 0xFFu);
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrtl") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/T1.BRF", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        CHECK(fwrite(file, 1, sizeof file, f) == sizeof file);
        (void)fclose(f);
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "RT-LOADER");
    shell_line(c, s, "NEW-SEGMENT 134,2,,,");
    shell_line(c, s, "LOAD T1,134,");
    shell_line(c, s, "WRITE-LOAD-ADDRESS 134");
    shell_line(c, s, "END-LOAD");
    shell_line(c, s, "EXIT-LOADER");
    screen_text(c, text, sizeof text);
    const bool loaded = strstr(text, "REAL TIME LOADER,  SINTRAN III VSX - L") != NULL &&
                        strstr(text, "*NEW-SEGMENT 134,2,,,") != NULL &&
                        strstr(text, "NO PRIORITY IN:  TPROG") != NULL &&
                        strstr(text, "L.ADR:      0  U.ADR:      2  C.LADR:      3") != NULL &&
                        strstr(text, "*EXIT-LOADER") != NULL && strstr(text, "not done") == NULL;
    CHECK(loaded);
    if (!loaded)
    {
        printf("%s\n", text);
    }
    /* Back at the @ prompt: a line typed now is a command again. */
    shell_line(c, s, "WHO-IS-ON");
    CHECK(strstr(screen_text(c, text, sizeof text), "@WHO-IS-ON ") != NULL);

    /* Inside a MODE job the loader takes the job's lines, each echoed as it stands with CR LF after
     * its "*" (lane 2 run RTL3, nd-lang docs/measurements/rt-commands-lane2-2026-12-06.md section 4);
     * after EXIT-LOADER the job's next line is a command again. */
    (void)snprintf(path, sizeof path, "%s/SYSTEM/RTM.MODE", dir);
    f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("@RT-LOADER\r\nWRITE-LOAD-ADDRESS 134\r\nEXIT-LOADER\r\n@CC JOB GOES ON\r\n", f);
        (void)fclose(f);
    }
    shell_line(c, s, "MODE RTM,TERMINAL");
    screen_text(c, text, sizeof text);
    const bool job = strstr(text, "*WRITE-LOAD-ADDRESS 134") != NULL &&
                     strstr(text, "ILLEGAL SEGMENT NUMBER") != NULL && strstr(text, "*EXIT-LOADER") != NULL &&
                     strstr(text, "@CC JOB GOES ON") != NULL && strstr(text, "not carried out") == NULL;
    CHECK(job);
    if (!job)
    {
        printf("%s\n", text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 0); /* no program ran */
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* ESCAPE at the RT LOADER's "*" ends the loader: CR LF, then the @ prompt, and the next line is a
 * command (lane 2, SINTRAN III VSX/500 L on nd100x, three runs the same:
 * "VSX - L\r\n\r\n*\r\n@"). */
static void test_shell_rt_loader_escape(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrte") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "RT-LOADER");
    SxLineResult before;
    sx_session_result(s, &before);
    (void)sx_console_put_key(c, 033);
    /* The loader's end counts as a line once the @ is drawn; without the ESCAPE taken the loader
     * keeps waiting at "*" and this wait ends at its 300 s limit. */
    SxLineResult now;
    sx_session_result(s, &now);
    const uint64_t deadline = SDL_GetTicks() + 300000u;
    while (now.lines <= before.lines && SDL_GetTicks() < deadline)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
        sx_session_result(s, &now);
    }
    CHECK(now.lines > before.lines);
    shell_line(c, s, "CRE-FI SXRTE:DATA,0");

    int at = -1;
    for (int n = 0; n < SX_CONSOLE_ROWS; n++)
    {
        if (strstr(screen_row(c, n), "REAL TIME LOADER,  SINTRAN III VSX - L") != NULL)
        {
            at = n;
            break;
        }
    }
    CHECK(at >= 0 && at + 3 < SX_CONSOLE_ROWS);
    if (at >= 0 && at + 3 < SX_CONSOLE_ROWS)
    {
        CHECK(strcmp(screen_row(c, at + 1), "") == 0);
        CHECK(strcmp(screen_row(c, at + 2), "*") == 0);
        CHECK(strcmp(screen_row(c, at + 3), "@CRE-FI SXRTE:DATA,0") == 0);
    }
    (void)snprintf(path, sizeof path, "%s/SYSTEM/SXRTE.DATA", dir);
    struct stat st;
    CHECK(stat(path, &st) == 0); /* the line after the ESCAPE ran as a command */
    if (stat(path, &st) != 0)
    {
        printf("%s\n", screen_text(c, text, sizeof text));
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Read <dir>/<name> into out with bit 7 (parity) left out. Returns the length, -1 when missing. */
static long read_text7(const char *dir, const char *name, char *out, size_t cap)
{
    char path[600];
    (void)snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL || cap == 0)
    {
        return -1;
    }
    const size_t n = fread(out, 1, cap - 1, f);
    (void)fclose(f);
    for (size_t i = 0; i < n; i++)
    {
        out[i] = (char)((unsigned char)out[i] & 0x7Fu);
        out[i] = (out[i] == '\0') ? ' ' : out[i];
    }
    out[n] = '\0';
    return (long)n;
}

/* sintranx's own texts written during a MODE job (not in sintranx yet) go into the job's
 * output file, as ndmonlib's own texts do, not onto the window (owner, 2026-12-03). */
static void test_shell_mode_own_texts(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxmot") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    /* SET-PERIPHERAL-FILE is a SINTRAN command that ndmonlib does not carry out. */
    CHECK(write_text(dir, "SYSTEM/JOB.MODE", "@SET-PERIPHERAL-FILE\r@WHO-IS-ON\r") == 0);
    CHECK(write_text(dir, "SYSTEM/OUT.SYMB", "") == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    shell_line(c, s, "MODE JOB,OUT");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "not in sintranx") == NULL);
    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s); /* closes the job's output file */
    char out[4096];
    CHECK(read_text7(dir, "SYSTEM/OUT.SYMB", out, sizeof out) > 0);
    const bool in_file = strstr(out, "SET-PERIPHERAL-FILE: not in sintranx yet") != NULL &&
                         strstr(out, "===>") != NULL;
    CHECK(in_file);
    if (!in_file)
    {
        printf("screen:\n%s\nfile:\n%s\n", text, out);
    }
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* ---- RT programs (nd100.h RT host) ---- */

typedef struct
{
    const char *name;
    int running;
} RtLook;

static int rt_look_call(void *arg)
{
    RtLook *l = arg;
    const MonRtProgram *p = mon_rt_find(l->name);
    l->running = (p != NULL) ? p->running : -1;
    return 0;
}

/* Waits (on the window's change signal, at most about 60 s: valgrind runs the first RT start slowly) until the RT program has ended. */
static bool rt_wait_ended(SxKernel *k, SxConsole *c, const char *name)
{
    RtLook l = {name, 1};
    for (int i = 0; i < 3000; i++)
    {
        (void)sx_kernel_call(k, rt_look_call, &l, NULL);
        if (l.running == 0)
        {
            return true;
        }
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        (void)sx_console_wait_change(c, gen, 20);
    }
    return false;
}

/* Waits (as above) until the window shows text. */
static bool screen_waits_for(SxConsole *c, const char *want, char *text, size_t size)
{
    for (int i = 0; i < 3000; i++)
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        const uint64_t gen = sx_console_read_grid(c, grid, NULL, NULL);
        if (strstr(screen_text(c, text, size), want) != NULL)
        {
            return true;
        }
        (void)sx_console_wait_change(c, gen, 20);
    }
    return false;
}

/* Does the RT program's log (SYSTEM)NAME:SLOG hold a console line with this text? Read after
 * rt_wait_ended: the program's lines are all there then (nd100.c rt_end_call). */
static bool rt_logged(const char *dir, const char *name, const char *want)
{
    char file[64];
    (void)snprintf(file, sizeof file, "SYSTEM/%s.SLOG", name);
    static char log[8192];
    if (read_text7(dir, file, log, sizeof log) <= 0)
    {
        printf("no %s in %s\n", file, dir);
        return false;
    }
    for (const char *at = strstr(log, "[sintranx: copy of console output] "); at != NULL;
         at = strstr(at + 1, "[sintranx: copy of console output] "))
    {
        const char *end = strchr(at, '\n');
        const char *hit = strstr(at, want);
        if (hit != NULL && (end == NULL || hit < end))
        {
            return true;
        }
    }
    printf("%s has no line with %s:\n%s\n", file, want, log);
    return false;
}

/* The loader dialogue lane 2 used for REGSA (run RTL6) and DEV1A, DEV1B (run 3): a segment of ring
 * 2, DECLARE-PROGRAM with a blank address, LOAD, END-LOAD, CHANGE-RT-DESCRIPTION with priority 50,
 * segment one, ring 2 and the rest blank. */
static void rt_load(SxConsole *c, SxSession *s, const char *name, const char *segment)
{
    char line[80];
    shell_line(c, s, "RT-LOADER");
    (void)snprintf(line, sizeof line, "NEW-SEGMENT %s,2,,,", segment);
    shell_line(c, s, line);
    (void)snprintf(line, sizeof line, "DECLARE-PROGRAM %s", name);
    shell_line(c, s, line);
    shell_line(c, s, "");
    (void)snprintf(line, sizeof line, "LOAD %s,%s,", name, segment);
    shell_line(c, s, line);
    shell_line(c, s, "END-LOAD");
    shell_line(c, s, "CHANGE-RT-DESCRIPTION");
    shell_line(c, s, name);
    shell_line(c, s, "50");
    shell_line(c, s, segment);
    shell_line(c, s, "");
    shell_line(c, s, "");
    shell_line(c, s, "2");
    shell_line(c, s, "");
    shell_line(c, s, "");
    shell_line(c, s, "EXIT-LOADER");
}

/* RT of REGSA, DEV1A and DEV1B (tests/data/README.md), at the console (terminal 1) logged in as
 * SYSTEM, against lane 2: REGSA prints the registers RT started it with, all 0 the first time and
 * what it left at its MON 0 the second (rt-start-lane2-2026-12-06.md section 2); DEV1A writes A on
 * device 1 (skip, A 101B) and gets error 5 reading it; DEV1B gets -1 for both 122B, then B and the
 * same (rt-loading-lane2-2026-12-05.md section 4). Each line also lands in (SYSTEM)NAME:SLOG with
 * the sintranx mark. */
static void test_rt_programs(void)
{
    const char *src = getenv("SX_TEST_SRC");
    CHECK(src != NULL);
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrtp") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    static const char *const files[] = {"REGSA", "DEV1A", "DEV1B", "LOOPA"};
    for (size_t i = 0; src != NULL && i < SDL_arraysize(files); i++)
    {
        char from[600];
        (void)snprintf(from, sizeof from, "%s/tests/data/%s.BRF", src, files[i]);
        (void)snprintf(path, sizeof path, "%s/SYSTEM/%s.BRF", dir, files[i]);
        static unsigned char data[8192];
        FILE *in = fopen(from, "rb");
        const size_t n = (in != NULL) ? fread(data, 1, sizeof data, in) : 0u;
        if (in != NULL)
        {
            (void)fclose(in);
        }
        FILE *out = fopen(path, "wb");
        CHECK(n > 0 && out != NULL && fwrite(data, 1, n, out) == n);
        if (out != NULL)
        {
            (void)fclose(out);
        }
        if (n == 0)
        {
            printf("cannot read %s\n", from);
        }
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    /* What each run printed is read from its log (NAME:SLOG, a copy of every line it wrote on
     * device 1, complete once the program has ended: rt_end_call writes it before
     * mon_rt_ended), not from the screen: there the shell's @ prompt may land inside the
     * program's line, and that order is BUGS S59 (open). */
    rt_load(c, s, "REGSA", "135");
    shell_line(c, s, "RT REGSA");
    CHECK(rt_wait_ended(k, c, "REGSA"));
    const bool first = rt_logged(dir, "REGSA", "000000 000000 000000 000000 000000 000000");
    CHECK(first);
    shell_line(c, s, "RT REGSA");
    CHECK(rt_wait_ended(k, c, "REGSA"));
    const bool second = rt_logged(dir, "REGSA", "000011 000022 000044 000033 000064 000055");
    CHECK(second);
    (void)screen_text(c, text, sizeof text);
    if (!first || !second)
    {
        printf("%s\n", text);
    }

    /* sintranx --mon-log (sx_runner_set_mon_log): an RT program writes the same monitor-call log
     * as a program typed at a terminal, one file per run in <root>/MON-LOG, named with RT where a
     * terminal program has T<terminal>. DEV1A's first call is 2B with 'A' (101B) in A. */
    sx_runner_set_mon_log(r, true);
    rt_load(c, s, "DEV1A", "132");
    shell_line(c, s, "RT DEV1A");
    CHECK(rt_wait_ended(k, c, "DEV1A"));
    const bool dev1a = rt_logged(dir, "DEV1A", "S 000101 N 000005");
    CHECK(dev1a);
    sx_runner_set_mon_log(r, false);
    {
        char logdir[700];
        (void)snprintf(logdir, sizeof logdir, "%s/MON-LOG", dir);
        DIR *d = opendir(logdir);
        CHECK(d != NULL);
        char logfile[1024] = "";
        int found = 0;
        for (struct dirent *e = (d != NULL) ? readdir(d) : NULL; e != NULL; e = readdir(d))
        {
            if (strncmp(e->d_name, "DEV1A-", 6) == 0 && strstr(e->d_name, "-RT-") != NULL)
            {
                (void)snprintf(logfile, sizeof logfile, "%s/%s", logdir, e->d_name);
                found++;
            }
        }
        if (d != NULL)
        {
            (void)closedir(d);
        }
        CHECK(found == 1);
        static char rtlog[16384];
        CHECK(found == 1 && read_small_file(logfile, rtlog, sizeof rtlog) > 0);
        const bool rt_logged = strstr(rtlog, "program  DEV1A") != NULL &&
                               strstr(rtlog, "#1 ND-100 MON 2B ") != NULL &&
                               strstr(rtlog, "  in     A=000101B") != NULL &&
                               strstr(rtlog, "\nended    ") != NULL;
        CHECK(rt_logged);
        if (!rt_logged)
        {
            printf("RT log %s:\n%s\n", logfile, rtlog);
        }
    }
    rt_load(c, s, "DEV1B", "133");
    shell_line(c, s, "RT DEV1B");
    CHECK(rt_wait_ended(k, c, "DEV1B"));
    const bool dev1b = rt_logged(dir, "DEV1B", "177777 177777 S 000102 N 000005");
    CHECK(dev1b);
    if (!dev1a || !dev1b)
    {
        printf("%s\n", screen_text(c, text, sizeof text));
    }

    /* LOOPA prints L and loops for ever; ABORT returns only when it has ended: lane 2 showed the
     * aborted program PASSIVE at once (rt-commands-lane2-2026-12-06.md, run RTL4). */
    rt_load(c, s, "LOOPA", "136");
    shell_line(c, s, "RT LOOPA");
    RtLook loop = {"LOOPA", 0};
    (void)sx_kernel_call(k, rt_look_call, &loop, NULL);
    CHECK(loop.running == 1);
    shell_line(c, s, "ABORT LOOPA");
    (void)sx_kernel_call(k, rt_look_call, &loop, NULL);
    CHECK(loop.running == 0);
    CHECK(rt_wait_ended(k, c, "LOOPA"));

    char log[4096];
    CHECK(read_text7(dir, "SYSTEM/REGSA.SLOG", log, sizeof log) > 0);
    const bool logged = strstr(log, "[sintranx: copy of console output] 000000 000000 000000 000000 000000 000000\n") != NULL &&
                        strstr(log, "[sintranx: copy of console output] 000011 000022 000044 000033 000064 000055\n") != NULL;
    CHECK(logged);
    if (!logged)
    {
        printf("log:\n%s\n", log);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 5);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* An RT program with a second segment. Lane 2 started DSDS of DS-LOAD-SW-D04, whose description holds
 * segment one DSDSSEG (PIT 2, protection RF) and segment two DSDDSEG (PIT 1), NPIT 2B, APIT 1B, ring 1, and it
 * ran to its own end (nd-lang docs/measurements/test-content-lane2-2026-12-17.md sections 4 and 8). Two
 * loader segments are made here: segment one holds BSET ONE SSPTM, LDA ,B 3 and MON 0B at 2000B and 111B at
 * 2003B, segment two 555B at 2003B. The RT host's start (nd100.c rt_start) runs it with B 2000B. Status bit 0
 * is 0 at the start, so data goes through NPIT (segment one) until the program sets it (lane 2, probe PTA,
 * test-content-lane2-2026-12-17.md section 11; nd100x 638ca77): after BSET ONE SSPTM the load reads segment
 * two's word through APIT, so the register block it ends with holds A 555B. The test calls the host's start as ndmonlib's RT
 * command does (mon_command_line.c run_rt: actual := initial, P := start address, running := 1). */
typedef struct
{
    int started;
    uint16_t a;
    char why[300];
} TwoSeg;

static int two_seg_image(MonRtSegment *s, unsigned at, const uint16_t *w, unsigned n, unsigned high)
{
    s->image.words = calloc(0x10000u, sizeof *s->image.words);
    if (s->image.words == NULL)
    {
        return -1;
    }
    for (unsigned i = 0; i < n; i++)
    {
        s->image.words[at + i] = w[i];
    }
    s->image.low = at;
    s->image.high = high;
    s->image.loaded = 1;
    s->pages = 1;
    return 0;
}

static int two_seg_start_call(void *arg)
{
    TwoSeg *t = arg;
    char why[256] = "";
    unsigned one = 0, two = 0;
    MonRtProgram *p = NULL;
    if (mon_rt_declare("TWOSG", &p, why, sizeof why) != 0 || mon_rt_segment_new(0141, 1, &one, why, sizeof why) != 0 ||
        mon_rt_segment_new(0142, 1, &two, why, sizeof why) != 0)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: %s", why);
        return 0;
    }
    MonRtSegment *s1 = mon_rt_segment(one);
    MonRtSegment *s2 = mon_rt_segment(two);
    static const uint16_t code[] = {0174200, 0044403, 0153000, 0111}; /* BSET ONE SSPTM; LDA ,B 3; MON 0B; 111B */
    static const uint16_t data[] = {0555};
    if (s1 == NULL || s2 == NULL || two_seg_image(s1, 02000, code, 4, 02003) != 0 ||
        two_seg_image(s2, 02003, data, 1, 02003) != 0)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: no segment or no memory");
        return 0;
    }
    s1->pit = 2;
    s1->read_fetch_only = 1;
    s2->pit = 1;
    p->initial.segment1 = one;
    p->initial.segment2 = two;
    p->initial.npit = 2;
    p->initial.apit = 1;
    p->initial.ring = 1;
    p->initial.priority = 50;
    p->start_address = 02000;
    p->actual = p->initial;
    memset(p->regs, 0, sizeof p->regs);
    p->regs[0] = 02000;
    p->regs[7] = 02000;
    const MonRtHost *h = &mon_system()->rt.host;
    if (h->start == NULL || h->start(h->context, p, t->why, sizeof t->why) != 0)
    {
        return 0;
    }
    p->running = 1;
    p->started = 1;
    t->started = 1;
    return 0;
}

static int two_seg_end_call(void *arg)
{
    TwoSeg *t = arg;
    const MonRtProgram *p = mon_rt_find("TWOSG");
    t->a = (p != NULL) ? p->regs[3] : 0u;
    return 0;
}

static void test_rt_two_segments(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrt2") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    TwoSeg t;
    memset(&t, 0, sizeof t);
    (void)sx_kernel_call(k, two_seg_start_call, &t, NULL);
    CHECK(t.started == 1);
    if (t.started != 1)
    {
        printf("RT TWOSG not started: %s\n", t.why);
    }
    else
    {
        CHECK(rt_wait_ended(k, c, "TWOSG"));
        (void)sx_kernel_call(k, two_seg_end_call, &t, NULL);
        CHECK(t.a == 0555u);
        if (t.a != 0555u)
        {
            printf("TWOSG ended with A %06o, not 000555 (segment two's word)\n", (unsigned)t.a);
        }
    }
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, (uint32_t)t.started);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* An RT program on one segment that holds READ-PROGFILE's two banks, as UEXPS on lane 2 (NPIT 2B, APIT 1B,
 * ring 0, no segment two; nd-lang docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md run UE3): its page faults
 * showed that the normal page table holds the SECOND bank from address 0 (UEXPS started at 0 ran Bank 2's words, and
 * its data references, status bit 0 being 0 at the start, went through the same table). Here the second bank holds
 * LDA ,B 3 and MON 0B at 2000B and 444B at 2003B, the first bank 555B at 2003B; the program ends with A 444B. */
static int banks_start_call(void *arg)
{
    TwoSeg *t = arg;
    char why[256] = "";
    unsigned one = 0;
    MonRtProgram *p = NULL;
    if (mon_rt_declare("BANKS", &p, why, sizeof why) != 0 || mon_rt_segment_new(0143, 0, &one, why, sizeof why) != 0)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: %s", why);
        return 0;
    }
    MonRtSegment *s = mon_rt_segment(one);
    static const uint16_t code[] = {0044403, 0153000, 0, 0444}; /* LDA ,B 3; MON 0B; 0; 444B */
    static const uint16_t data[] = {0555};
    if (s == NULL || two_seg_image(s, 02003, data, 1, 02003) != 0)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: no segment or no memory");
        return 0;
    }
    s->upper.words = calloc(0x10000u, sizeof *s->upper.words);
    if (s->upper.words == NULL)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: no memory");
        return 0;
    }
    for (unsigned i = 0; i < 4u; i++)
    {
        s->upper.words[02000u + i] = code[i];
    }
    s->upper.low = 02000;
    s->upper.high = 02003;
    s->upper.loaded = 1;
    s->pit = 1;
    p->initial.segment1 = one;
    p->initial.npit = 2;
    p->initial.apit = 1;
    p->initial.ring = 0;
    p->initial.priority = 0101;
    p->start_address = 02000;
    p->actual = p->initial;
    memset(p->regs, 0, sizeof p->regs);
    p->regs[0] = 02000;
    p->regs[7] = 02000;
    const MonRtHost *h = &mon_system()->rt.host;
    if (h->start == NULL || h->start(h->context, p, t->why, sizeof t->why) != 0)
    {
        return 0;
    }
    p->running = 1;
    p->started = 1;
    t->started = 1;
    return 0;
}

static int banks_end_call(void *arg)
{
    TwoSeg *t = arg;
    const MonRtProgram *p = mon_rt_find("BANKS");
    t->a = (p != NULL) ? p->regs[3] : 0u;
    return 0;
}

static void test_rt_two_banks(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrtb") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    TwoSeg t;
    memset(&t, 0, sizeof t);
    (void)sx_kernel_call(k, banks_start_call, &t, NULL);
    CHECK(t.started == 1);
    if (t.started != 1)
    {
        printf("RT BANKS not started: %s\n", t.why);
    }
    else
    {
        CHECK(rt_wait_ended(k, c, "BANKS"));
        (void)sx_kernel_call(k, banks_end_call, &t, NULL);
        CHECK(t.a == 0444u);
        if (t.a != 0444u)
        {
            printf("BANKS ended with A %06o, not 000444 (the second bank's word)\n", (unsigned)t.a);
        }
    }
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, (uint32_t)t.started);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* An RT program that reads a page outside its segment. Lane 2, RT UEXPS typed on the console (nd-lang
 * docs/measurements/rt-loader-ueseg-lane2-2026-12-18.md runs UE1, UE3 and UE5): the read at 47326B of 177777B
 * (page table 2, page 77B) printed on the console, after the @, CR LF and "ERROR   * 15B:16B * <date> *
 * UEXPS.47326B", "          SINTRAN III Runtime System", "          Outside segment bounds",
 * "          Page number...........277B"; afterwards LIST-RT-DESCRIPTION showed it PASSIVE with P 047326, the
 * faulting instruction. Here BANKS (as above) holds LDA ,X 0 and MON 0B at 2000B of its second bank and starts
 * with X 177777B: the read goes to page table 2 page 77B, which its segment does not hold. */
static int outside_start_call(void *arg)
{
    TwoSeg *t = arg;
    char why[256] = "";
    unsigned one = 0;
    MonRtProgram *p = NULL;
    if (mon_rt_declare("BANKO", &p, why, sizeof why) != 0 || mon_rt_segment_new(0144, 0, &one, why, sizeof why) != 0)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: %s", why);
        return 0;
    }
    MonRtSegment *s = mon_rt_segment(one);
    static const uint16_t data[] = {0555};
    if (s == NULL || two_seg_image(s, 02003, data, 1, 02003) != 0 ||
        (s->upper.words = calloc(0x10000u, sizeof *s->upper.words)) == NULL)
    {
        (void)snprintf(t->why, sizeof t->why, "set-up: no segment or no memory");
        return 0;
    }
    s->upper.words[02000] = 0046000; /* LDA ,X 0 */
    s->upper.words[02001] = 0153000; /* MON 0B */
    s->upper.low = 02000;
    s->upper.high = 02001;
    s->upper.loaded = 1;
    s->pit = 1;
    p->initial.segment1 = one;
    p->initial.npit = 2;
    p->initial.apit = 1;
    p->initial.ring = 0;
    p->initial.priority = 0101;
    p->start_address = 02000;
    p->actual = p->initial;
    memset(p->regs, 0, sizeof p->regs);
    p->regs[0] = 02000;
    p->regs[1] = 0177777;
    const MonRtHost *h = &mon_system()->rt.host;
    if (h->start == NULL || h->start(h->context, p, t->why, sizeof t->why) != 0)
    {
        return 0;
    }
    p->running = 1;
    p->started = 1;
    t->started = 1;
    return 0;
}

static int outside_end_call(void *arg)
{
    TwoSeg *t = arg;
    const MonRtProgram *p = mon_rt_find("BANKO");
    t->a = (p != NULL) ? p->regs[0] : 0u;
    return 0;
}

static void test_rt_outside_segment(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrto") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *th = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(th != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];
    CHECK(screen_waits_for(c, "@", text, sizeof text));
    TwoSeg t;
    memset(&t, 0, sizeof t);
    (void)sx_kernel_call(k, outside_start_call, &t, NULL);
    CHECK(t.started == 1);
    if (t.started != 1)
    {
        printf("RT BANKO not started: %s\n", t.why);
    }
    else
    {
        CHECK(rt_wait_ended(k, c, "BANKO"));
        const bool shown = screen_waits_for(c, "Page number...........277B", text, sizeof text);
        CHECK(shown);
        CHECK(strstr(text, "ERROR   * 15B:16B * ") != NULL);
        CHECK(strstr(text, " * BANKO.2000B") != NULL);
        CHECK(strstr(text, "\n          SINTRAN III Runtime System") != NULL);
        CHECK(strstr(text, "\n          Outside segment bounds") != NULL);
        if (!shown)
        {
            printf("%s\n", text);
        }
        (void)sx_kernel_call(k, outside_end_call, &t, NULL);
        CHECK(t.a == 02000u);
        if (t.a != 02000u)
        {
            printf("BANKO ended with P %06o, not 002000 (the faulting instruction)\n", (unsigned)t.a);
        }
    }
    sx_console_close(c);
    SDL_WaitThread(th, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, (uint32_t)t.started);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* An RT program started again (REPEAT): nd-lang probe MONYJ on lane 2 (MONYJ ran XFRRH+XFWAK on its
 * empty port, then sent a message to that port; SINTRAN started it again after each MON 0 until
 * ABORT; docs/measurements/xmsg-rt-xfprv-xfwak-2026-12-06.md). REPTA does the same in short: XFOPN,
 * XFRRH+XFWAK of the port, XFGET 10B, XFP2M, XFSND 14B to the port, writes R CR LF on device 1, XFDCT,
 * MON 0. The words come from nd100-as (octal in the comments) in a hand-made BRF (BEG, the words,
 * END, EOF), loaded at 0 as rt_load loads REGSA. Not named TPROG: the RT descriptions stay
 * from test to test, and shell_rt_loader's MAIN TPROG would find it there. Each start writes
 * one R; three of them show it was started again twice; ABORT ends it. */
static void test_rt_repeat(void)
{
    static const uint16_t words[] = {
        0171012, /* SAT 12B      XFOPN */
        0153200, /* MON 200B */
        0004033, /* STA P1 */
        0050031, /* LDT KRRH     XFRRH+XFWAK */
        0044031, /* LDA P1 */
        0153200, /* MON 200B     (empty port: the wake-up bit) */
        0171002, /* SAT 2        XFGET */
        0170410, /* SAA 10B */
        0153200, /* MON 200B */
        0171027, /* SAT 27B      XFP2M */
        0044023, /* LDA P1 */
        0153200, /* MON 200B     A D: the magic number of the port */
        0054021, /* LDX P1       XFSND to it */
        0171014, /* SAT 14B */
        0153200, /* MON 200B */
        0171001, /* SAT 1 */
        0170522, /* SAA 122B     R CR LF on device 1 */
        0153002, /* MON 2B       (OUTBT comes back at P+2) */
        0153000, /* MON 0B       (skipped) */
        0170415, /* SAA 15B */
        0153002, /* MON 2B */
        0153000, /* MON 0B       (skipped) */
        0170412, /* SAA 12B */
        0153002, /* MON 2B */
        0153000, /* MON 0B       (skipped) */
        0171001, /* SAT 1        XFDCT */
        0153200, /* MON 200B */
        0153000, /* MON 0B */
        0040040, /* KRRH: XFRRH+XFWAK */
        0000000, /* P1 */
    };
    uint8_t brf[1 + 3 * SDL_arraysize(words) + 3 + 1];
    size_t n = 0;
    unsigned sum = 017u + 021u;
    brf[n++] = 017;                                   /* BEG */
    for (size_t i = 0; i < SDL_arraysize(words); i++) /* LF word */
    {
        brf[n++] = 001;
        brf[n++] = (uint8_t)(words[i] >> 8);
        brf[n++] = (uint8_t)(words[i] & 0xFFu);
        sum += 001u + words[i];
    }
    brf[n++] = 021;                                   /* END and its checksum */
    brf[n++] = (uint8_t)(((0u - sum) >> 8) & 0xFFu);
    brf[n++] = (uint8_t)((0u - sum) & 0xFFu);
    brf[n++] = 023;                                   /* EOF */
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrtr") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/REPTA.BRF", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        CHECK(fwrite(brf, 1, n, f) == n);
        (void)fclose(f);
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    rt_load(c, s, "REPTA", "137");
    shell_line(c, s, "RT REPTA");
    char rows[3 * (SX_CONSOLE_COLS + 1)];
    size_t m = 0;
    for (int row = 0; row < 3; row++) /* three window rows that hold R alone */
    {
        rows[m++] = 'R';
        for (int col = 1; col < SX_CONSOLE_COLS; col++)
        {
            rows[m++] = ' ';
        }
        rows[m++] = (row < 2) ? '\n' : '\0';
    }
    const bool again = screen_waits_for(c, rows, text, sizeof text);
    CHECK(again);
    RtLook look = {"REPTA", 0};
    (void)sx_kernel_call(k, rt_look_call, &look, NULL);
    CHECK(look.running == 1);
    shell_line(c, s, "ABORT REPTA");
    CHECK(rt_wait_ended(k, c, "REPTA"));
    if (!again)
    {
        char slog[4096];
        printf("%s\nlog:\n%s\n", text,
               (read_text7(dir, "SYSTEM/REPTA.SLOG", slog, sizeof slog) > 0) ? slog : "(none)");
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* On the kernel thread: the number of XMSG ports the RT program `name` holds open. */
typedef struct PortCount
{
    const char *name;
    unsigned ports;
} PortCount;

static int port_count_call(void *arg)
{
    PortCount *pc = arg;
    const MonRtProgram *p = mon_rt_find(pc->name);
    pc->ports = 0u;
    for (uint16_t port = 1u; p != NULL && port <= MON_XMSG_PORTS; port++)
    {
        if (mon_xmsg_port_owner(mon_xmsg_system(), port) == (MonXmsgTask)p->address)
        {
            pc->ports++;
        }
    }
    return 0;
}

/* The same as rt_repeat with no XFDCT before the MON 0 (REPTC): the ports of a run go with it. */
static void test_rt_repeat_ports(void)
{
    static const uint16_t words[] = {
        0171012, /* SAT 12B      XFOPN */
        0153200, /* MON 200B */
        0004033, /* STA P1 */
        0050031, /* LDT KRRH     XFRRH+XFWAK */
        0044031, /* LDA P1 */
        0153200, /* MON 200B     (empty port: the wake-up bit) */
        0171002, /* SAT 2        XFGET */
        0170410, /* SAA 10B */
        0153200, /* MON 200B */
        0171027, /* SAT 27B      XFP2M */
        0044023, /* LDA P1 */
        0153200, /* MON 200B     A D: the magic number of the port */
        0054021, /* LDX P1       XFSND to it */
        0171014, /* SAT 14B */
        0153200, /* MON 200B */
        0171001, /* SAT 1 */
        0170522, /* SAA 122B     R CR LF on device 1 */
        0153002, /* MON 2B       (OUTBT comes back at P+2) */
        0153000, /* MON 0B       (skipped) */
        0170415, /* SAA 15B */
        0153002, /* MON 2B */
        0153000, /* MON 0B       (skipped) */
        0170412, /* SAA 12B */
        0153002, /* MON 2B */
        0153000, /* MON 0B       (skipped) */
        0171001, /* SAT 1 */
        0170400, /* SAA 0        (no XFDCT: the port stays open to the program's MON 0) */
        0153000, /* MON 0B */
        0040040, /* KRRH: XFRRH+XFWAK */
        0000000, /* P1 */
    };
    uint8_t brf[1 + 3 * SDL_arraysize(words) + 3 + 1];
    size_t n = 0;
    unsigned sum = 017u + 021u;
    brf[n++] = 017;                                   /* BEG */
    for (size_t i = 0; i < SDL_arraysize(words); i++) /* LF word */
    {
        brf[n++] = 001;
        brf[n++] = (uint8_t)(words[i] >> 8);
        brf[n++] = (uint8_t)(words[i] & 0xFFu);
        sum += 001u + words[i];
    }
    brf[n++] = 021;                                   /* END and its checksum */
    brf[n++] = (uint8_t)(((0u - sum) >> 8) & 0xFFu);
    brf[n++] = (uint8_t)((0u - sum) & 0xFFu);
    brf[n++] = 023;                                   /* EOF */
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxrtp") == 0);
    char path[600];
    (void)snprintf(path, sizeof path, "%s/SYSTEM", dir);
    CHECK(sx_mkdir(path, 0755) == 0);
    (void)snprintf(path, sizeof path, "%s/SYSTEM/REPTC.BRF", dir);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        CHECK(fwrite(brf, 1, n, f) == n);
        (void)fclose(f);
    }
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    Procs procs;
    procs_up(&procs, r);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "SYSTEM", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    rt_load(c, s, "REPTC", "140");   /* rt_repeat took segment 137, and RT descriptions stay */
    shell_line(c, s, "RT REPTC");
    char rows[3 * (SX_CONSOLE_COLS + 1)];
    size_t m = 0;
    for (int row = 0; row < 3; row++) /* three window rows that hold R alone */
    {
        rows[m++] = 'R';
        for (int col = 1; col < SX_CONSOLE_COLS; col++)
        {
            rows[m++] = ' ';
        }
        rows[m++] = (row < 2) ? '\n' : '\0';
    }
    const bool again = screen_waits_for(c, rows, text, sizeof text);
    CHECK(again);
    RtLook look = {"REPTC", 0};
    (void)sx_kernel_call(k, rt_look_call, &look, NULL);
    CHECK(look.running == 1);
    /* Each start opened a port and did not close it: the end of each run closes it (nd-lang probe
     * MONYN on lane 2, run RTY4: the second start's XFSND from the first start's port gave XEIPN;
     * docs/measurements/xmsg-background-wake-2026-12-06.md), so the program holds one port at most. */
    PortCount pc = {"REPTC", 0};
    (void)sx_kernel_call(k, port_count_call, &pc, NULL);
    CHECK(pc.ports <= 1u);
    if (pc.ports > 1u)
    {
        printf("REPTC holds %u XMSG ports after three starts\n", pc.ports);
    }
    shell_line(c, s, "ABORT REPTC");
    CHECK(rt_wait_ended(k, c, "REPTC"));
    if (!again)
    {
        char slog[4096];
        printf("%s\nlog:\n%s\n", text,
               (read_text7(dir, "SYSTEM/REPTC.SLOG", slog, sizeof slog) > 0) ? slog : "(none)");
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_programs_reap(sx_runner_subsystems(r), true);
    sx_runner_destroy(r);
    procs_check_and_free(&procs, 1);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* EXPLAIN and DESCRIBE (shell/own_commands.h) print a command's description from the SINTRAN help
 * (help/sx_help.h) in the terminal; the name is taken with the @ prompt's short forms; an unknown
 * or ambiguous name gets an answer that says so. DE stays SINTRAN III's AMBIGUOUS COMMAND. */
static void test_shell_explain(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxexpl") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    ShellArgs a = {c, r, s};
    SDL_Thread *t = SDL_CreateThread(shell_thread, "shell", &a);
    CHECK(t != NULL);
    char text[SX_CONSOLE_ROWS * (SX_CONSOLE_COLS + 1) + 1];

    /* CC's page fits the 25 lines: the typed line, the name, the manual's page, nothing of ours
     * (sintranx carries CC out) */
    shell_line(c, s, "EXPLAIN CC");
    screen_text(c, text, sizeof text);
    const char *at = strstr(text, "@EXPLAIN CC");
    CHECK(at != NULL && strstr(at, "Comment. The command or text which follows has no effect.") != NULL &&
          strstr(at, "2. There should be a space between the second C and the text.") != NULL);
    CHECK(strstr(text, "sintranx") == NULL && strstr(text, "nd100x") == NULL);
    /* LIST-FILES by its short form: the end of the manual's page, rule 3 with what follows its ':' */
    shell_line(c, s, "EXPL LI-FI");
    screen_text(c, text, sizeof text);
    at = strstr(text, "may contain the following parameters:");
    CHECK(at != NULL &&
          strstr(at, "system(user(password:project)).(directory:user)file:type;version") != NULL);
    shell_line(c, s, "EXPLAIN LIST-F");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "EXPLAIN: LIST-F fits more than one command:") != NULL);
    shell_line(c, s, "EXPLAIN XYZZY");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "EXPLAIN: no command is called XYZZY") != NULL);
    shell_line(c, s, "DESCRIBE");
    screen_text(c, text, sizeof text);
    CHECK(strstr(text, "DESCRIBE: name a command, for example DESCRIBE LIST-FILES") != NULL);
    shell_line(c, s, "DE");
    screen_text(c, text, sizeof text);
    at = strstr(text, "@DE");
    CHECK(at != NULL && strstr(at, "AMBIGUOUS COMMAND") != NULL);
    if (strstr(text, "AMBIGUOUS COMMAND") == NULL)
    {
        printf("%s\n", text);
    }

    sx_console_close(c);
    SDL_WaitThread(t, NULL);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

/* Every form that could reach an own command (each start of EXPLAIN and of DESCRIBE: the own
 * names have one part, so no other form fits them) goes through ndmonlib's command lookup as it
 * did without the own list: a form SINTRAN III's list finds (mon_command_find) is that command
 * (EXP is EXPAND-FILE), an ambiguous one is AMBIGUOUS COMMAND, and only a form that fits no
 * SINTRAN III command reaches the own one. With test_help's check of every short form of every
 * command, no real command's resolution changes. */
static void test_shell_own_forms(void)
{
    char dir[SX_TEMP_DIR_MAX];
    CHECK(sx_temp_dir_make(dir, sizeof dir, "sxown") == 0);
    CHECK(write_users(dir) == 0);
    SxKernel *k = sx_kernel_start();
    CHECK(sx_core_start(k, dir) == 0);
    char why[512] = "";
    SxRunner *r = sx_runner_create(k, dir, why, sizeof why);
    CHECK(r != NULL);
    SxConsole *c = sx_console_create();
    SxSession *s = sx_session_create(r, c, "GUEST", 0);
    CHECK(s != NULL);
    size_t to_own = 0;
    for (size_t o = 0; o < g_sx_own_command_count; o++)
    {
        const char *own = g_sx_own_commands[o];
        for (size_t len = 1; len <= strlen(own); len++)
        {
            char form[40];
            (void)snprintf(form, sizeof form, "%.*s", (int)len, own);
            const char *found = NULL;
            const int sintran = mon_command_find(0, form, len, &found);
            MonCommandStep step;
            const int rc = sx_session_line_begin(r, s, form, &step);
            if (rc == MON_COMMAND_ASK)
            {
                (void)sx_session_line_answer(r, s, NULL, &step);
            }
            if (sintran == 0)
            {
                CHECK(rc != MON_COMMAND_HOST && step.command != NULL &&
                      strcmp(step.command, found) == 0);
            }
            else if (sintran == MON_COMMAND_AMBIGUOUS)
            {
                CHECK(rc == MON_COMMAND_DONE && step.command == NULL);
            }
            else
            {
                CHECK(rc == MON_COMMAND_HOST && step.own_index == o);
                to_own++;
            }
            if (strcmp(form, "EXP") == 0)
            {
                CHECK(sintran == 0 && strcmp(found, "EXPAND-FILE") == 0);
            }
        }
    }
    /* EXPL..EXPLAIN (4) and DES..DESCRIBE (6) */
    CHECK(to_own == 10);
    sx_session_destroy(r, s);
    sx_console_destroy(c);
    sx_runner_destroy(r);
    CHECK(sx_core_stop(k) == 0);
    sx_kernel_stop(k);
    remove_tree(dir);
}

const TestCase run_tests[] = {
    {"rt_programs", test_rt_programs},
    {"rt_repeat", test_rt_repeat},
    {"rt_two_segments", test_rt_two_segments},
    {"rt_two_banks", test_rt_two_banks},
    {"rt_outside_segment", test_rt_outside_segment},
    {"rt_repeat_ports", test_rt_repeat_ports},
    {"shell_mode_own_texts", test_shell_mode_own_texts},
    {"shell_mode_job", test_shell_mode_job},
    {"shell_mode_termination", test_shell_mode_termination},
    {"shell_rt_loader", test_shell_rt_loader},
    {"shell_rt_loader_escape", test_shell_rt_loader_escape},
    {"time_used_after_nd100", test_time_used_after_nd100},
    {"shell_session_commands", test_shell_session_commands},
    {"terminal_numbers", test_terminal_numbers},
    {"terminal_is_line", test_terminal_is_line},
    {"console_terminal", test_console_terminal},
    {"error_report_to_console", test_error_report_to_console},
    {"error_device_to_terminal1", test_error_device_to_terminal1},
    {"nd100_reads_keyboard", test_nd100_reads_keyboard},
    {"mon_log", test_mon_log},
    {"nd100_key_parity", test_nd100_key_parity},
    {"nd100_323B_segment0", test_nd100_323B_segment0},
    {"capital_when_typed", test_capital_when_typed},
    {"nd100_abort_while_waiting", test_nd100_abort_while_waiting},
    {"nd100_user_break", test_nd100_user_break},
    {"nd100_user_break_running", test_nd100_user_break_running},
    {"nd100_user_break_running_files", test_nd100_user_break_running_files},
    {"nd100_nul_not_written", test_nd100_nul_not_written},
    {"nd100_window", test_nd100_window},
    {"nd500_window", test_nd500_window},
    {"nd100_two_at_once", test_nd100_two_at_once},
    {"nd100_and_nd500", test_nd100_and_nd500},
    {"nd100_same_file", test_nd100_same_file},
    {"nd100_endless", test_nd100_endless},
    {"nd100_stop_in_hold", test_nd100_stop_in_hold},
    {"nd100_stop_in_timeout", test_nd100_stop_in_timeout},
    {"nd100_70b_starts_program", test_nd100_70b_starts_program},
    {"nd100_ended_session_not_loaded", test_nd100_ended_session_not_loaded},
    {"closed_window_leaves_no_record", test_closed_window_leaves_no_record},
    {"317b_starts_program", test_317b_starts_program},
    {"nd500_domain_host", test_nd500_domain_host},
    {"nd500_domain_file_form_desc", test_nd500_domain_file_form_desc},
    {"70b_has_command_runner", test_70b_has_command_runner},
    {"nd100_fault", test_nd100_fault},
    {"nd100_two_windows", test_nd100_two_windows},
    {"nd100_limit", test_nd100_limit},
    {"nd500_two_at_once", test_nd500_two_at_once},
    {"nd500_same_dom", test_nd500_same_dom},
    {"nd500_endless", test_nd500_endless},
    {"nd500_user_break_running", test_nd500_user_break_running},
    {"nd500_user_break_input", test_nd500_user_break_input},
    {"nd500_fault", test_nd500_fault},
    {"nd500_limit", test_nd500_limit},
    {"run_texts", test_run_texts},
    {"shell_file_commands", test_shell_file_commands},
    {"shell_escape_at_question", test_shell_escape_at_question},
    {"shell_bare_name_dom", test_shell_bare_name_dom},
    {"shell_privileged_bpun", test_shell_privileged_bpun},
    {"shell_privileged_bpun_console", test_shell_privileged_bpun_console},
    {"shell_illegal_bpun_console", test_shell_illegal_bpun_console},
    {"shell_errormessage_bpun", test_shell_errormessage_bpun},
    {"shell_errormessage_bpun_console", test_shell_errormessage_bpun_console},
    {"console_login", test_console_login},
    {"terminal_logout_relogin", test_terminal_logout_relogin},
    {"shell_user_commands", test_shell_user_commands},
    {"run_nd500_program", test_run_nd500_program},
    {"run_nd100_program", test_run_nd100_program},
    {"nd100_70b_logout", test_nd100_70b_logout},
    {"nd100_70b_mode", test_nd100_70b_mode},
    {"nd100_machine_setting", test_nd100_machine_setting},
    {"nd100_70b_mode_stops", test_nd100_70b_mode_stops},
    {"nd100_error_end_crlf", test_nd100_error_end_crlf},
    {"prog_bank2_not_on_file", test_prog_bank2_not_on_file},
    {"shell_binary_commands", test_shell_binary_commands},
    {"shell_bpun_by_name", test_shell_bpun_by_name},
    {"reentrant_subsystem", test_reentrant_subsystem},
    {"session_users", test_session_users},
    {"settings_after_restart", test_settings_after_restart},
    {"reaper", test_reaper},
    {"logout_reservations", test_logout_reservations},
    {"shell_explain", test_shell_explain},
    {"shell_own_forms", test_shell_own_forms},
    {NULL, NULL},
};
