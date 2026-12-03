/*
 * line.c - a terminal at the other end of a network line (see line.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "line.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "console.h"
#include "mon_terminal_state.h"
#include "shell.h"
#include "xterm_keys.h"

/* The own terminal's device number in SINTRAN III. */
#define OWN_TERMINAL 1u

/* Typed bytes are not taken in when fewer keys than this still fit (a byte gives at most two). */
#define KEY_ROOM 2u

struct SxLine
{
    SxConsole *con;
    SxSession *session;
    SxRunner *runner;
    SxTasks *tasks;
    int task_id;
    SDL_Thread *shell;
    SxXterm keys; /* the network thread only */
    int terminal_type;

    void (*wake)(void *ctx);
    void *ctx;

    /* Guards what follows. Taken with the console's lock held (the output tap), so nothing of the
     * console's is called under it. */
    SDL_Mutex *lock;
    SDL_Condition *taken; /* text was taken, or the line is going */
    char *text;           /* ring of SX_LINE_BUFFER bytes */
    size_t head;
    size_t count;
    bool overrun;
    bool going;    /* sx_line_close: nobody waits for room any more */
    bool finished; /* the shell ended */
};

/* ---- text out ---- */

/* The console's output tap, with the console's lock held, often on the kernel thread. NUL and DEL
 * are fill that a terminal does not show. */
static void tap(void *ctx, const char *text, size_t len)
{
    SxLine *l = ctx;
    SDL_LockMutex(l->lock);
    for (size_t i = 0; i < len && !l->overrun; i++)
    {
        const uint8_t ch = (uint8_t)((uint8_t)text[i] & 0x7Fu);
        if (ch == 0u || ch == 0x7Fu)
        {
            continue;
        }
        if (l->count == SX_LINE_BUFFER)
        {
            l->overrun = true;
            break;
        }
        l->text[(l->head + l->count) % SX_LINE_BUFFER] = (char)ch;
        l->count++;
    }
    SDL_UnlockMutex(l->lock);
    l->wake(l->ctx);
}

/* On a program's thread, before a monitor call: wait while the client is behind. */
static void wait_room(void *ctx, const volatile int *stop)
{
    SxLine *l = ctx;
    SDL_LockMutex(l->lock);
    while (l->count >= SX_LINE_HIGH && !l->going && !l->overrun &&
           __atomic_load_n(stop, __ATOMIC_ACQUIRE) == 0)
    {
        /* The stop flag has no condition of its own, so it is looked at ten times a second. */
        (void)SDL_WaitConditionTimeout(l->taken, l->lock, 100);
    }
    SDL_UnlockMutex(l->lock);
}

size_t sx_line_take(SxLine *l, char *out, size_t max)
{
    if (l == NULL || out == NULL)
    {
        return 0;
    }
    SDL_LockMutex(l->lock);
    const size_t n = (l->count < max) ? l->count : max;
    for (size_t i = 0; i < n; i++)
    {
        out[i] = l->text[(l->head + i) % SX_LINE_BUFFER];
    }
    l->head = (l->head + n) % SX_LINE_BUFFER;
    l->count -= n;
    SDL_BroadcastCondition(l->taken);
    SDL_UnlockMutex(l->lock);
    return n;
}

size_t sx_line_waiting(SxLine *l)
{
    if (l == NULL)
    {
        return 0;
    }
    SDL_LockMutex(l->lock);
    const size_t n = l->count;
    SDL_UnlockMutex(l->lock);
    return n;
}

bool sx_line_finished(SxLine *l)
{
    if (l == NULL)
    {
        return true;
    }
    SDL_LockMutex(l->lock);
    const bool f = l->finished || l->overrun;
    SDL_UnlockMutex(l->lock);
    return f;
}

bool sx_line_overrun(SxLine *l)
{
    if (l == NULL)
    {
        return false;
    }
    SDL_LockMutex(l->lock);
    const bool o = l->overrun;
    SDL_UnlockMutex(l->lock);
    return o;
}

/* ---- keys in ---- */

static bool can_take_keys(SxLine *l)
{
    return sx_console_peek_keys(l->con, NULL, 0) + KEY_ROOM <= SX_CONSOLE_KEYS;
}

size_t sx_line_put(SxLine *l, const uint8_t *bytes, size_t n)
{
    if (l == NULL || bytes == NULL)
    {
        return 0;
    }
    size_t i = 0;
    while (i < n && can_take_keys(l))
    {
        uint16_t keys[2];
        const int got = sx_xterm_byte(&l->keys, bytes[i], keys);
        for (int k = 0; k < got; k++)
        {
            (void)sx_console_put_key(l->con, keys[k]); /* closed: nobody reads it any more */
        }
        i++;
    }
    return i;
}

void sx_line_idle(SxLine *l)
{
    if (l != NULL && sx_xterm_idle(&l->keys))
    {
        (void)sx_console_put_key(l->con, 033u);
    }
}

void sx_line_eof(SxLine *l)
{
    if (l != NULL)
    {
        sx_console_close(l->con); /* the keys typed before it are still read */
    }
}

/* ---- the terminal ---- */

static int SDLCALL shell_thread(void *arg)
{
    SxLine *l = arg;
    const int rc = sx_shell_run(l->con, l->runner, l->session);
    SDL_LockMutex(l->lock);
    l->finished = true;
    SDL_UnlockMutex(l->lock);
    l->wake(l->ctx);
    return rc;
}

int sx_line_terminal_type(const char *term)
{
    static const char *const VT100_LIKE[] = {"xterm", "vt1", "vt2", "vt3", "vt4", "vt5",
                                             "putty", "screen", "tmux", "linux", "rxvt"};
    for (size_t i = 0; term != NULL && i < sizeof VT100_LIKE / sizeof VT100_LIKE[0]; i++)
    {
        if (strncasecmp(term, VT100_LIKE[i], strlen(VT100_LIKE[i])) == 0)
        {
            return 6; /* DEC VT100 in DDBTABLES-G06:VTM (ndmonlib mon_terminal_types.h) */
        }
    }
    return 0;
}

/* On the kernel thread, the session served. */
static int set_type_call(void *arg)
{
    const SxLine *l = arg;
    mon_set_terminal_type(OWN_TERMINAL, l->terminal_type);
    return 0;
}

static void free_line(SxLine *l)
{
    sx_session_destroy(l->runner, l->session); /* gives the session's resources back */
    sx_console_destroy(l->con);
    SDL_DestroyCondition(l->taken);
    SDL_DestroyMutex(l->lock);
    SDL_free(l->text);
    SDL_free(l);
}

static SxLine *new_line_of(const SxLineStart *start)
{
    SxLine *l = SDL_calloc(1, sizeof *l);
    if (l == NULL)
    {
        return NULL;
    }
    l->task_id = -1;
    l->runner = start->runner;
    l->tasks = start->tasks;
    l->wake = start->wake;
    l->ctx = start->ctx;
    l->keys.lf_is_return = (start->term == NULL);
    l->terminal_type = sx_line_terminal_type(start->term);
    l->lock = SDL_CreateMutex();
    l->taken = SDL_CreateCondition();
    l->text = SDL_malloc(SX_LINE_BUFFER);
    /* The client is the terminal and answers itself: the console keeps the screen for the
     * MCP tools only, as the type the client said (6 VT100, else a TDV 2200), silent. */
    l->con = sx_console_create_as((l->terminal_type == 6) ? RT_MODEL_VT100 : RT_MODEL_TDV2200,
                                  false);
    if (l->lock == NULL || l->taken == NULL || l->text == NULL || l->con == NULL)
    {
        free_line(l);
        return NULL;
    }
    sx_console_set_output(l->con, tap, l);
    return l;
}

SxLine *sx_line_open(const SxLineStart *start, char *why, size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return NULL;
    }
    why[0] = '\0';
    if (start == NULL || start->runner == NULL || start->user == NULL || start->wake == NULL)
    {
        (void)snprintf(why, whyn, "bad argument");
        return NULL;
    }
    SxLine *l = new_line_of(start);
    if (l == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    l->session = sx_session_create(l->runner, l->con, start->user, start->login);
    if (l->session == NULL)
    {
        (void)snprintf(why, whyn, "no SINTRAN session could be made");
        free_line(l);
        return NULL;
    }
    sx_session_set_line(l->session, wait_room, l);
    if (sx_session_kernel_call(l->runner, l->session, set_type_call, l, NULL) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread is stopping");
        free_line(l);
        return NULL;
    }
    char name[SX_TASK_NAME_MAX];
    (void)snprintf(name, sizeof name, "ssh %.27s", (start->from != NULL) ? start->from : "");
    l->task_id = sx_tasks_add(l->tasks, SX_TASK_USER, name, start->user, "shell", start->login);
    l->shell = SDL_CreateThread(shell_thread, "line shell", l);
    if (l->shell == NULL)
    {
        (void)snprintf(why, whyn, "no thread for the shell");
        (void)sx_tasks_remove(l->tasks, l->task_id); /* -1: it had none */
        free_line(l);
        return NULL;
    }
    return l;
}

void sx_line_close(SxLine *l)
{
    if (l == NULL)
    {
        return;
    }
    SDL_LockMutex(l->lock);
    l->going = true;
    SDL_BroadcastCondition(l->taken);
    bool finished = l->finished;
    SDL_UnlockMutex(l->lock);
    /* What was typed ahead is dropped before the close, or the shell would still carry it out.
     * The shell may take a key or start a program in between, so this is done until it ends. */
    while (!finished)
    {
        while (sx_console_poll_key(l->con) >= 0)
        {
        }
        sx_console_close(l->con);
        sx_session_abort(l->session);
        SDL_LockMutex(l->lock);
        if (!l->finished)
        {
            (void)SDL_WaitConditionTimeout(l->taken, l->lock, 50);
        }
        finished = l->finished;
        SDL_UnlockMutex(l->lock);
    }
    SDL_WaitThread(l->shell, NULL);
    (void)sx_tasks_remove(l->tasks, l->task_id); /* -1: it had none */
    free_line(l);
}
