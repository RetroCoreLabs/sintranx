/*
 * test_proc.c - the process record (proc/proc.h): numbers, what a program holds and its release
 * however the program ends. No window is opened on screen.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "proc.h"
#include "test.h"
#include "windemo.h"

#define MEMORY 1024u

typedef struct
{
    SxWinService *w;
    SxLogins *logins;
    SxTasks *tasks;
    SxProcTable *t;
} World;

static void world_up(World *o)
{
    o->w = sx_win_create();
    o->logins = sx_logins_create();
    o->tasks = sx_tasks_create(o->logins);
    o->t = sx_procs_create(o->w, o->tasks, o->logins);
    CHECK(o->t != NULL);
}

static void world_down(World *o)
{
    sx_procs_destroy(o->t);
    sx_tasks_destroy(o->tasks);
    sx_logins_destroy(o->logins);
    sx_win_destroy(o->w);
}

static uint32_t begin(World *o, const char *name)
{
    const SxProcStart s = {name, "GUEST", "native program", SX_MACHINE_NATIVE, 0, MEMORY, 0};
    return sx_proc_start(o->t, &s);
}

/* Opens a window for a program through its own call memory; the status. */
static int open_window(World *o, uint32_t number)
{
    uint8_t *b = NULL;
    const SxWinMemory *mem = sx_proc_memory(o->t, number, &b);
    if (mem == NULL || b == NULL)
    {
        return SX_WIN_BAD_ADDRESS;
    }
    memset(b, 0, SX_WIN_BLOCK_MAX);
    sx_win_put16(&b[SX_WB_FUNCTION], SX_WIN_OPEN_WINDOW);
    sx_win_put16(&b[SX_WB_VERSION], SX_WIN_VERSION);
    sx_win_put32(&b[SX_WB_SIZE], SX_WB_OPEN_SIZE);
    sx_win_put16(&b[SX_WB_OPEN_W], 200);
    sx_win_put16(&b[SX_WB_OPEN_H], 100);
    return sx_win_mon175(o->w, number, mem, 0);
}

/* The order release functions ran in, as digits. */
static char s_order[32];

static void note(void *context)
{
    const size_t n = strlen(s_order);
    if (n + 1 < sizeof s_order)
    {
        s_order[n] = *(const char *)context;
        s_order[n + 1] = '\0';
    }
}

static void add_notes(World *o, uint32_t number)
{
    static char digits[] = "123";
    s_order[0] = '\0';
    CHECK(sx_proc_add_release(o->t, number, note, &digits[0]) == 0);
    CHECK(sx_proc_add_release(o->t, number, note, &digits[1]) == 0);
    CHECK(sx_proc_add_release(o->t, number, note, &digits[2]) == 0);
}

static void test_numbers(void)
{
    World o;
    world_up(&o);
    const uint32_t a = begin(&o, "A");
    const uint32_t b = begin(&o, "B");
    CHECK(a != 0 && b != 0 && a != b);
    CHECK(sx_procs_count(o.t) == 2);
    CHECK(sx_proc_end(o.t, a) == 0);
    const uint32_t c = begin(&o, "C");
    CHECK(c != 0 && c != a && c != b); /* an ended program's number is not used again */
    CHECK(sx_proc_end(o.t, b) == 0);
    CHECK(sx_proc_end(o.t, c) == 0);
    CHECK(sx_procs_count(o.t) == 0);
    world_down(&o);
}

static void test_record(void)
{
    World o;
    world_up(&o);
    char why[128];
    const uint32_t login = sx_login_start(o.logins, "RONNY", SX_LOGIN_DESKTOP, why, sizeof why);
    const SxProcStart s = {"EDIT", "RONNY", "ND-500 program", SX_MACHINE_ND500, login, 0, 0};
    const uint32_t n = sx_proc_start(o.t, &s);
    SxProcInfo i;
    memset(&i, 0, sizeof i);
    CHECK(sx_proc_info(o.t, n, &i) == 0);
    CHECK(i.number == n && i.machine == SX_MACHINE_ND500 && i.session == login);
    CHECK(strcmp(i.name, "EDIT") == 0 && strcmp(i.user, "RONNY") == 0);
    CHECK(i.started != 0 && i.task_id > 0);
    CHECK(sx_proc_memory(o.t, n, NULL) == NULL); /* asked for none */
    CHECK(sx_tasks_count(o.tasks, SX_TASK_USER) == 1);
    CHECK(sx_win_add_program(o.w, n) == SX_WIN_BAD_ARGUMENT); /* known already */
    CHECK(sx_proc_end(o.t, n) == 0);
    CHECK(sx_tasks_count(o.tasks, SX_TASK_USER) == 0);
    CHECK(sx_proc_info(o.t, n, &i) == -1);
    CHECK(sx_win_add_program(o.w, n) == SX_WIN_OK); /* the window call forgot it */
    world_down(&o);
}

static void test_arguments(void)
{
    World o;
    world_up(&o);
    CHECK(sx_procs_create(NULL, o.tasks, NULL) == NULL);
    CHECK(sx_procs_create(o.w, NULL, NULL) == NULL);
    const SxProcStart no_name = {NULL, "U", "W", SX_MACHINE_NATIVE, 0, 0, 0};
    const SxProcStart ok = {"N", "U", "W", SX_MACHINE_NATIVE, 0, 0, 0};
    CHECK(sx_proc_start(NULL, &ok) == 0);
    CHECK(sx_proc_start(o.t, NULL) == 0);
    CHECK(sx_proc_start(o.t, &no_name) == 0);
    const uint32_t n = begin(&o, "N");
    CHECK(n != 0);
    CHECK(sx_proc_add_release(o.t, n, NULL, NULL) == -1);
    CHECK(sx_proc_add_release(o.t, n + 1, note, NULL) == -1);
    CHECK(sx_proc_stop(o.t, n + 1) == -1);
    CHECK(sx_proc_end(o.t, 0) == -1);
    static char digit[] = "x";
    s_order[0] = '\0';
    for (int i = 0; i < SX_PROC_RELEASE_MAX; i++)
    {
        CHECK(sx_proc_add_release(o.t, n, note, digit) == 0);
    }
    CHECK(sx_proc_add_release(o.t, n, note, digit) == -1); /* full */
    CHECK(sx_proc_end(o.t, n) == 0);
    CHECK(strlen(s_order) == SX_PROC_RELEASE_MAX);
    world_down(&o);
}

/* No room in the window call: the start is refused and leaves nothing behind. */
static void test_start_refused(void)
{
    World o;
    world_up(&o);
    uint32_t last = 0;
    size_t started = 0;
    for (uint32_t n = begin(&o, "P"); n != 0 && started < 100; n = begin(&o, "P"))
    {
        last = n;
        started++;
    }
    CHECK(started > 1 && started < 100);
    CHECK(sx_procs_count(o.t) == started);
    CHECK(sx_tasks_count(o.tasks, SX_TASK_USER) == started);
    CHECK(sx_proc_end(o.t, last) == 0);
    const uint32_t again = begin(&o, "P");
    CHECK(again > last);
    world_down(&o);
}

/* Each way a record ends: normally, stopped first, with the table. */
static void test_release(void)
{
    World o;
    world_up(&o);
    const uint32_t n = begin(&o, "N");
    add_notes(&o, n);
    CHECK(open_window(&o, n) == SX_WIN_OK && sx_win_count(o.w) == 1);
    CHECK(sx_proc_end(o.t, n) == 0);
    CHECK(strcmp(s_order, "321") == 0);
    CHECK(sx_win_count(o.w) == 0);
    CHECK(sx_proc_end(o.t, n) == -1); /* twice: nothing more happens */
    CHECK(strcmp(s_order, "321") == 0);

    const uint32_t stopped = begin(&o, "S");
    add_notes(&o, stopped);
    CHECK(open_window(&o, stopped) == SX_WIN_OK);
    CHECK(sx_proc_stop(o.t, stopped) == 0);
    CHECK(sx_win_count(o.w) == 0);                            /* windows close at once ... */
    CHECK(s_order[0] == '\0' && sx_procs_count(o.t) == 1);    /* ... the record stays */
    CHECK(open_window(&o, stopped) == SX_WIN_WOKEN);          /* its memory still works */
    CHECK(sx_proc_stop(o.t, stopped) == 0);
    CHECK(sx_proc_end(o.t, stopped) == 0);
    CHECK(strcmp(s_order, "321") == 0);
    CHECK(sx_proc_stop(o.t, stopped) == -1);

    const uint32_t left = begin(&o, "L");
    add_notes(&o, left);
    CHECK(open_window(&o, left) == SX_WIN_OK);
    sx_procs_destroy(o.t);
    o.t = NULL;
    CHECK(strcmp(s_order, "321") == 0);
    CHECK(sx_win_count(o.w) == 0);
    CHECK(sx_tasks_count(o.tasks, SX_TASK_USER) == 0);
    world_down(&o);
}

/* A release function may use the table: its own program is already out of it. */
typedef struct
{
    SxProcTable *t;
    uint32_t number;
    int end_again;
    int add;
} Reenter;

static void reenter(void *context)
{
    Reenter *e = context;
    e->end_again = sx_proc_end(e->t, e->number);
    e->add = sx_proc_add_release(e->t, e->number, note, e);
}

static void test_release_uses_table(void)
{
    World o;
    world_up(&o);
    const uint32_t n = begin(&o, "N");
    Reenter e = {o.t, n, 0, 0};
    CHECK(sx_proc_add_release(o.t, n, reenter, &e) == 0);
    CHECK(sx_proc_end(o.t, n) == 0);
    CHECK(e.end_again == -1 && e.add == -1);
    world_down(&o);
}

/* A program on its own thread in WAIT-EVENT with no time limit. */
typedef struct
{
    World *o;
    uint32_t number;
    const SxWinMemory *mem;
    SDL_AtomicInt status;
} Waiter;

static int SDLCALL wait_thread(void *arg)
{
    Waiter *p = arg;
    SDL_SetAtomicInt(&p->status, sx_win_mon175(p->o->w, p->number, p->mem, 0));
    return 0;
}

static void test_end_while_waiting(void)
{
    World o;
    world_up(&o);
    const uint32_t n = begin(&o, "W");
    add_notes(&o, n);
    CHECK(open_window(&o, n) == SX_WIN_OK);
    uint8_t *b = NULL;
    Waiter p;
    memset(&p, 0, sizeof p);
    p.o = &o;
    p.number = n;
    p.mem = sx_proc_memory(o.t, n, &b);
    CHECK(p.mem != NULL && b != NULL);
    if (p.mem != NULL && b != NULL)
    {
        memset(b, 0, SX_WIN_BLOCK_MAX);
        sx_win_put16(&b[SX_WB_FUNCTION], SX_WIN_WAIT_EVENT);
        sx_win_put16(&b[SX_WB_VERSION], SX_WIN_VERSION);
        sx_win_put32(&b[SX_WB_SIZE], SX_WB_WAIT_SIZE);
        sx_win_put32(&b[SX_WB_WAIT_TIMEOUT], UINT32_MAX);
        SDL_SetAtomicInt(&p.status, 12345);
        SDL_Thread *t = SDL_CreateThread(wait_thread, "waiter", &p);
        CHECK(t != NULL);
        SDL_Delay(50); /* gives it time to reach the wait; either order must end it */
        CHECK(SDL_GetAtomicInt(&p.status) == 12345);
        CHECK(sx_proc_stop(o.t, n) == 0);
        SDL_WaitThread(t, NULL);
        CHECK(SDL_GetAtomicInt(&p.status) == SX_WIN_WOKEN);
        CHECK(sx_win_get16s(&b[SX_WB_STATUS]) == SX_WIN_WOKEN); /* the memory is still there */
    }
    CHECK(sx_proc_end(o.t, n) == 0);
    CHECK(strcmp(s_order, "321") == 0);
    CHECK(sx_win_count(o.w) == 0 && sx_procs_count(o.t) == 0);
    world_down(&o);
}

static void test_two_programs(void)
{
    World o;
    world_up(&o);
    const uint32_t a = begin(&o, "A");
    const uint32_t b = begin(&o, "B");
    uint8_t *ma = NULL;
    uint8_t *mb = NULL;
    CHECK(sx_proc_memory(o.t, a, &ma) != NULL && sx_proc_memory(o.t, b, &mb) != NULL);
    CHECK(ma != NULL && mb != NULL && ma != mb);
    CHECK(open_window(&o, a) == SX_WIN_OK && open_window(&o, b) == SX_WIN_OK);
    add_notes(&o, b);
    CHECK(sx_win_count(o.w) == 2);
    CHECK(sx_proc_end(o.t, a) == 0);
    CHECK(sx_win_count(o.w) == 1 && sx_procs_count(o.t) == 1); /* b keeps all it has */
    CHECK(s_order[0] == '\0' && sx_tasks_count(o.tasks, SX_TASK_USER) == 1);
    CHECK(open_window(&o, b) == SX_WIN_OK);
    CHECK(sx_proc_end(o.t, b) == 0);
    CHECK(strcmp(s_order, "321") == 0 && sx_win_count(o.w) == 0);
    world_down(&o);
}

/* The window demo's number, memory and task line come from its record, and go with it. */
static void test_demo_record(void)
{
    World o;
    world_up(&o);
    char why[256] = "";
    SxSubsystems *ss = sx_subsystems_create(NULL);
    CHECK(sx_subsystems_add(ss, sx_native_subsystem(), why, sizeof why) == 0);
    CHECK(sx_native_add(ss, sx_windemo_program(), NULL) == 0);
    sx_subsystems_set_procs(ss, o.t);
    const SxProgramWhere where = {.user = "GUEST"};
    const uint32_t d = sx_program_start(ss, &where, "Window demo", "", why, sizeof why);
    CHECK(d != 0);
    SxProcInfo info;
    CHECK(sx_proc_info(o.t, d, &info) == 0 && strcmp(info.name, "Window demo") == 0);
    CHECK(info.machine == SX_MACHINE_NATIVE && strcmp(info.user, "GUEST") == 0);
    CHECK(sx_procs_count(o.t) == 1 && sx_tasks_count(o.tasks, SX_TASK_USER) == 1);
    const Uint64 end = SDL_GetTicks() + 2000;
    while (sx_win_count(o.w) != 4 && SDL_GetTicks() < end) /* window, label, two buttons */
    {
        SDL_Delay(5);
    }
    CHECK(sx_win_count(o.w) == 4);
    CHECK(sx_program_stop(ss, d) == 0);
    sx_programs_reap(ss, true);
    CHECK(sx_procs_count(o.t) == 0 && sx_tasks_count(o.tasks, SX_TASK_USER) == 0);
    CHECK(sx_win_count(o.w) == 0);
    sx_subsystems_destroy(ss);
    world_down(&o);
}

const TestCase proc_tests[] = {
    {"proc_numbers", test_numbers},
    {"proc_record", test_record},
    {"proc_arguments", test_arguments},
    {"proc_start_refused", test_start_refused},
    {"proc_release", test_release},
    {"proc_release_uses_table", test_release_uses_table},
    {"proc_end_while_waiting", test_end_while_waiting},
    {"proc_two_programs", test_two_programs},
    {"proc_demo_record", test_demo_record},
    {NULL, NULL},
};
