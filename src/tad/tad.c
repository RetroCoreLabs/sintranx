/*
 * tad.c - TADADM in sintranx (see tad.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * What sintranx must wire is listed in ndmonlib src/tadadm/mon_tadadm_service.h (the host hook and
 * MonTadHostFn), mon_tad_driver.h (the MON_TAD_EV_ events) and ndmonlib docs/BUGS.md M80. Fields
 * marked "kernel thread" are touched only there; the event queue is guarded by lock.
 */
#include "tad.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "kernel.h"
#include "mon_command.h"
#include "mon_command_line.h"
#include "mon_login.h"
#include "mon_mode.h"
#include "mon_rt_loader.h"
#include "mon_session.h"
#include "mon_tad.h"
#include "mon_tad_driver.h"
#include "mon_tadadm.h"
#include "mon_tadadm_service.h"
#include "mon_xmsg.h"
#include "password.h"
#include "run.h"

/* The first TAD number (mon_session.h MonTad.lu: 768 and up) and how far the listing looks. */
#define TAD_FIRST 768u
#define TAD_LAST  1023u
#define TAD_QUEUE 64u
#define LINE_MAX_TAD 200u

/* One TAD's session: made at ENTER, freed after DISCONNECTED (kernel thread). */
typedef struct
{
    uint16_t lu;
    MonSession mon;
    MonLogIn login;
    int task_id; /* the task list's row, -1 none (the host's own thread) */
    /* The program typed on this TAD (G14): its own thread, so the line of every other TAD goes on.
     * prog and prog_s are started, stopped and joined on the host's own thread only. */
    char prog_line[LINE_MAX_TAD];
    SDL_Thread *prog;
    SxSession *prog_s;
    SDL_AtomicInt prog_running; /* 1 from the start until the program's end, before its prompt */
    SDL_AtomicInt prog_escaped; /* the other system's ESCAPE stopped it (MON_TAD_EV_ESCAPE_PROGRAM) */
    bool gone; /* the connection ended (MON_TAD_EV_DISCONNECTED; kernel thread only) */
    struct SxTad *t;
} TadUser;

typedef struct
{
    uint16_t lu;
    int event;
} TadEvent;

struct SxTad
{
    SxRunner *r;
    void (*prog_start_hook)(void *ctx, SxSession *s); /* sx_tad_set_prog_start_hook */
    void *prog_start_ctx;
    SxKernel *k;
    /* kernel thread */
    MonTadadmService svc;
    bool running;
    bool in_after;
    uint64_t seen; /* the XMSG event counter when the service last ran */
    char stop[400];
    TadUser *users[MON_TAD_LINKS];
    SxTadClock clock; /* TADADM's HOLD loop's clock (sx_tad_set_clock); NULL: SDL_GetTicks */
    void *clock_ctx;
    /* guarded by lock */
    SDL_Mutex *lock;
    SDL_Condition *cond;
    TadEvent queue[TAD_QUEUE];
    size_t head;
    size_t count;
    bool busy; /* the own thread is on an event */
    bool quit;
    bool kick; /* sx_tad_wake: step the HOLD loop at once */
    SxTasks *tasks;
    SDL_Thread *thread;
};

/* ---- kernel thread ---- */

static TadUser **user_slot(SxTad *t, uint16_t lu, bool free_one)
{
    for (size_t i = 0; i < MON_TAD_LINKS; i++)
    {
        if (t->users[i] != NULL ? (t->users[i]->lu == lu) : free_one)
        {
            return &t->users[i];
        }
    }
    return NULL;
}

/* The service stops: the case is kept by name and nothing more is served. */
static void stop_by_name(SxTad *t, const char *what, const char *why)
{
    (void)snprintf(t->stop, sizeof t->stop, "%.60s: %.300s", what, (why != NULL) ? why : "(no text)");
    SDL_Log("TADADM stopped: %s", t->stop);
    if (t->running)
    {
        mon_tadadm_service_stop(&t->svc);
        t->running = false;
    }
}

/* false when the queue is full: the host refuses the event and the service stops by name. */
static bool queue_event(SxTad *t, uint16_t lu, int event)
{
    SDL_LockMutex(t->lock);
    if (t->count == TAD_QUEUE)
    {
        SDL_UnlockMutex(t->lock);
        return false;
    }
    t->queue[(t->head + t->count) % TAD_QUEUE] = (TadEvent){lu, event};
    t->count++;
    SDL_SignalCondition(t->cond);
    SDL_UnlockMutex(t->lock);
    return true;
}

/* MonTadHostFn (mon_tadadm_service.h): never re-enters the service; the work is queued. */
static int host_fn(void *host, MonTadLink *l, int event, MonSession **session, MonLogIn **login)
{
    SxTad *t = host;
    const uint16_t lu = l->tad->lu;
    if (event == MON_TAD_EV_ENTER)
    {
        TadUser **slot = user_slot(t, lu, true);
        if (slot == NULL || *slot != NULL)
        {
            return 0; /* a second session on one TAD, or no room: the service stops by name */
        }
        TadUser *u = calloc(1, sizeof *u);
        if (u == NULL)
        {
            return 0;
        }
        u->lu = lu;
        u->task_id = -1;
        mon_session_init(&u->mon);
        *slot = u;
        *session = &u->mon;
        *login = &u->login;
    }
    else if (event == MON_TAD_EV_DISCONNECTED)
    {
        TadUser **slot = user_slot(t, lu, false);
        if (slot != NULL)
        {
            /* The session is over: what it holds is given back and it leaves WHO-IS-ON. The
             * record is freed on the host's own thread through a kernel call, after the service
             * has closed the link (mon_tad_link_close runs after this returns). A running
             * program's session lets go of the link first, so the close finds the link's own
             * console on the record and the program's later calls touch no closed link. */
            (*slot)->gone = true; /* a program ending later prints nothing and gives no prompt */
            sx_session_tad_release((*slot)->prog_s);
            mon_session_end(&(*slot)->mon);
            mon_session_remove(&(*slot)->mon);
        }
    }
    return queue_event(t, lu, event) ? 1 : 0;
}

/* sx_kernel_set_after: XROUT and the service, while the event counter moves. */
static void after_call(void *ctx)
{
    SxTad *t = ctx;
    MonXmsg *k = mon_xmsg_system();
    if (!t->running || t->in_after || k == NULL)
    {
        return;
    }
    t->in_after = true;
    for (int i = 0; i < 64 && t->running; i++)
    {
        /* A letter sent to XROUT (XFSND with XFROU) is not queued on a port and does not move
         * the counter (mon_xmsg.h, mon_xmsg_send_xrout), so XROUT and the service run once after
         * every call, and again while the counter moves. */
        const uint64_t ev = mon_xmsg_events(k);
        if (i > 0 && ev == t->seen)
        {
            break;
        }
        t->seen = ev;
        const char *why = NULL;
        if (mon_xrout_serve(k, &why) != 1)
        {
            stop_by_name(t, "XROUT", why);
            break;
        }
        if (mon_tadadm_service_run(&t->svc, &why) != MON_TADADM_OK)
        {
            stop_by_name(t, "TADADM", why);
            break;
        }
    }
    t->in_after = false;
}

/* Text to a TAD's session console. */
static void tad_put(MonSession *s, const char *text)
{
    if (s->console == NULL)
    {
        return;
    }
    for (; *text != '\0'; text++)
    {
        s->console->write_char(s->console->context, (unsigned char)*text);
    }
}

static void prompt_on(SxTad *t, uint16_t lu)
{
    const char *why = NULL;
    MonTad *tad = mon_tad_find(lu);
    if (tad == NULL)
    {
        stop_by_name(t, "the TAD host", "the prompt for a TAD that is not in the table");
        return;
    }
    if (mon_tadadm_service_prompt(&t->svc, tad, SX_TAD_PROMPT, &why) != MON_TADADM_OK)
    {
        stop_by_name(t, "TADADM's prompt", why);
    }
}

/* START-TADADM, STOP-TADADM, TADADM on the kernel thread. 0, 1 or -1 as sx_tad_command. */
static int command_core(SxTad *t, const char *command, const char *params, char *out,
                        size_t outn)
{
    const char *why = NULL;
    while (*params == ' ' || *params == ',')
    {
        params++;
    }
    if (strcmp(command, "START-TADADM") == 0)
    {
        if (t->running)
        {
            (void)snprintf(out, outn, "a second START-TADADM while TADADM runs was not measured");
            return -1;
        }
        memset(&t->svc, 0, sizeof t->svc);
        t->svc.host_fn = host_fn;
        t->svc.host = t;
        t->stop[0] = '\0';
        if (mon_tadadm_service_start(&t->svc, mon_xmsg_system(), &why) != MON_TADADM_OK)
        {
            (void)snprintf(out, outn, "%s", (why != NULL) ? why : "TADADM's start-up stopped");
            return -1;
        }
        t->running = true;
        t->seen = mon_xmsg_events(mon_xmsg_system()) - 1u; /* the start-up's letters: served after */
        out[0] = '\0'; /* lane 2 printed nothing (tad-login-lane2-2026-12-07.md section 2) */
        return 0;
    }
    if (strcmp(command, "STOP-TADADM") == 0)
    {
        if (!t->running)
        {
            (void)snprintf(out, outn, "STOP-TADADM while TADADM is not running was not measured");
            return -1;
        }
        mon_tadadm_service_stop(&t->svc);
        t->running = false;
        out[0] = '\0';
        return 0;
    }
    if (strcmp(command, "TADADM") != 0)
    {
        return 1;
    }
    if (params[0] != '\0')
    {
        (void)snprintf(out, outn, "@TADADM with a parameter was not measured");
        return -1;
    }
    /* The line ends of @TADADM's lines are NOT MEASURED (ndmonlib BUGS.md M80): CR LF is
     * sintranx's line end for its texts, not a measured one. */
    if (!t->running)
    {
        (void)snprintf(out, outn, "%s\r\n%s\r\n", mon_tadadm_not_started[0],
                       mon_tadadm_not_started[1]);
        return 0;
    }
    /* Lane 2 printed one line, the bound TAD's, and nothing for the free ones (section 2). */
    size_t used = 0;
    out[0] = '\0';
    for (uint16_t lu = TAD_FIRST; lu <= TAD_LAST; lu++)
    {
        const MonTad *tad = mon_tad_find(lu);
        if (tad == NULL || tad->portno == 0u)
        {
            continue;
        }
        char line[LINE_MAX_TAD];
        if (mon_tadadm_service_list(&t->svc, lu, line, sizeof line, &why) != MON_TADADM_OK)
        {
            (void)snprintf(out, outn, "%s", (why != NULL) ? why : "the TAD's line stopped");
            return -1;
        }
        const int n = snprintf(out + used, outn - used, "%s\r\n", line);
        if (n < 0 || (size_t)n >= outn - used)
        {
            (void)snprintf(out, outn, "@TADADM: more lines than sintranx keeps");
            return -1;
        }
        used += (size_t)n;
    }
    return 0;
}

/* One command line on a TAD's session (served): ndmonlib's command line, as the shell gives it
 * (shell.c run_line). Returns true when it logged out. */
static bool run_tad_line(SxTad *t, TadUser *u, const char *line)
{
    MonCommandStep step;
    memset(&step, 0, sizeof step);
    int rc = mon_command_begin(line, NULL, 0, &step);
    while (rc == MON_COMMAND_CHECK)
    {
        mon_command_password_work(step.job);
        rc = mon_command_answer(NULL, &step);
    }
    char msg[600];
    const char *name = (step.command != NULL) ? step.command : line;
    msg[0] = '\0';
    switch (rc)
    {
    case MON_COMMAND_DONE:
        return step.command != NULL && strcmp(step.command, "LOGOUT") == 0;
    case MON_COMMAND_EMPTY:
        return false;
    case MON_COMMAND_NO_ROW: {
        char out[2048];
        const int done = command_core(t, name, (step.params != NULL) ? step.params : "", out,
                                      sizeof out);
        if (done == 0)
        {
            tad_put(&u->mon, out);
            return false;
        }
        if (done < 0)
        {
            (void)snprintf(msg, sizeof msg, "%.80s: not done: %.400s\r\n", name, out);
        }
        else
        {
            (void)snprintf(msg, sizeof msg, "%s: not in sintranx yet\r\n", name);
        }
        break;
    }
    case MON_COMMAND_REMOTE:
        /* The TAD's line runs on the kernel thread, which must not wait for another system. */
        mon_command_cancel();
        (void)snprintf(msg, sizeof msg,
                       "%s: not done: files on other systems from a TAD are not built\r\n", name);
        break;
    case MON_COMMAND_ASK:
        mon_command_cancel();
        (void)snprintf(msg, sizeof msg, "%s: not done: questions on a TAD are not built\r\n",
                       name);
        break;
    case MON_COMMAND_NO_SUCH:
        /* Not a command: a program name, run on the TAD's own program thread (input_call). */
        (void)snprintf(u->prog_line, sizeof u->prog_line, "%s", line);
        return false;
    case MON_COMMAND_MODE:
        mon_mode_end();
        (void)snprintf(msg, sizeof msg, "%s: not done: MODE on a TAD is not built\r\n", name);
        break;
    case MON_COMMAND_RT_LOADER:
        mon_rt_loader_session_gone(&u->mon);
        (void)snprintf(msg, sizeof msg, "%s: not done: RT-LOADER on a TAD is not built\r\n",
                       name);
        break;
    case MON_COMMAND_NOT_SUPPORTED:
        (void)snprintf(msg, sizeof msg, "%s: not done: %s\r\n", name, step.why);
        break;
    default:
        (void)snprintf(msg, sizeof msg, "%s: not done: ndmonlib answered %d\r\n", name, rc);
        break;
    }
    tad_put(&u->mon, msg);
    return false;
}

/* ---- the host's own thread: each step a kernel call ---- */

typedef struct
{
    SxTad *t;
    uint16_t lu;
    int event;
    bool right;
    bool logged_out;
    bool program;  /* INPUT: the line names a program; u->prog_line holds it */
    TadUser *u;    /* INPUT: the TAD's record, for the program thread */
    char user[MON_PASSWORD_TEXT_MAX + 1u];
    char password[MON_PASSWORD_TEXT_MAX + 2u];
    char out[2048];
    const char *command;
    const char *params;
    int rc;
} Job;

/* CHECK, first half: the name and password typed (the log-in record), copied for the check. */
static int take_login_call(void *arg)
{
    Job *j = arg;
    TadUser **slot = user_slot(j->t, j->lu, false);
    if (slot == NULL)
    {
        return -1;
    }
    (void)snprintf(j->user, sizeof j->user, "%s", (*slot)->login.user);
    memcpy(j->password, (*slot)->login.password, sizeof j->password);
    return 0;
}

/* CHECK, second half: the answer, then the first prompt. */
static int login_done_call(void *arg)
{
    Job *j = arg;
    SxTad *t = j->t;
    MonTad *tad = mon_tad_find(j->lu);
    const char *why = NULL;
    if (!t->running || tad == NULL)
    {
        return -1;
    }
    if (mon_tadadm_service_login_done(&t->svc, tad, j->right, &why) != MON_TADADM_OK)
    {
        stop_by_name(t, "TADADM's log-in", why);
        return -1;
    }
    prompt_on(t, j->lu);
    return 0;
}

static int stop_call(void *arg)
{
    Job *j = arg;
    stop_by_name(j->t, "the TAD host", j->out);
    return 0;
}

/* INPUT: the line from the session's console, CR LF, the command, then the prompt or, after a
 * LOGOUT, TADADM's part of it (mon_tadadm_service_logged_out). */
static int input_call(void *arg)
{
    Job *j = arg;
    SxTad *t = j->t;
    TadUser **slot = user_slot(t, j->lu, false);
    if (!t->running || slot == NULL)
    {
        return -1;
    }
    TadUser *u = *slot;
    MonSession *before = mon_session_serve(&u->mon);
    char line[LINE_MAX_TAD];
    size_t n = 0;
    for (;;)
    {
        const int c = u->mon.console->read_char(u->mon.console->context);
        if (c < 0 || (c & 0x7F) == '\r')
        {
            break;
        }
        if (n + 1u < sizeof line)
        {
            line[n++] = (char)(c & 0x7F); /* the partner sends even parity in bit 7 */
        }
    }
    line[n] = '\0';
    tad_put(&u->mon, "\r\n");
    u->prog_line[0] = '\0';
    j->logged_out = run_tad_line(t, u, line);
    (void)mon_session_serve(before);
    if (u->prog_line[0] != '\0')
    {
        /* The prompt comes after the program's end (prog_thread). */
        j->program = true;
        j->u = u;
        return 0;
    }
    if (!t->running)
    {
        return -1;
    }
    if (j->logged_out)
    {
        const char *why = NULL;
        MonTad *tad = mon_tad_find(j->lu);
        if (tad == NULL || mon_tadadm_service_logged_out(&t->svc, tad, &why) != MON_TADADM_OK)
        {
            stop_by_name(t, "TADADM after LOGOUT", why);
            return -1;
        }
        return 0;
    }
    prompt_on(t, j->lu);
    return 0;
}

/* ESCAPE with no program running on the TAD (handle stops a running one): CR LF, then
 * the prompt (mon_tad_driver.h MON_TAD_EV_ESCAPE_PROGRAM, section 4). ndmonlib takes every ESCAPE
 * after the log-in as in a program (BUGS.md M80: ESCAPE at the prompt was not measured). */
static int escape_call(void *arg)
{
    Job *j = arg;
    TadUser **slot = user_slot(j->t, j->lu, false);
    if (!j->t->running || slot == NULL)
    {
        return -1;
    }
    MonSession *before = mon_session_serve(&(*slot)->mon);
    tad_put(&(*slot)->mon, "\r\n");
    (void)mon_session_serve(before);
    prompt_on(j->t, j->lu);
    return 0;
}

/* ---- a program on a TAD: its own thread ---- */

typedef struct
{
    TadUser *u;
    const char *text;
} TadTextJob;

/* On the kernel thread: the program's end text to the link, then the prompt. */
static int prog_end_call(void *arg)
{
    TadTextJob *j = arg;
    SxTad *t = j->u->t;
    /* Not running any more before the prompt goes out: the partner's next line, which can only
     * come after the prompt, is the @ prompt's again (handle, MON_TAD_EV_INPUT). */
    SDL_SetAtomicInt(&j->u->prog_running, 0);
    if (!t->running || j->u->gone || user_slot(t, j->u->lu, false) == NULL ||
        mon_tad_find(j->u->lu) == NULL)
    {
        return -1;
    }
    MonSession *before = mon_session_serve(&j->u->mon);
    tad_put(&j->u->mon, j->text);
    (void)mon_session_serve(before);
    prompt_on(t, j->u->lu);
    return 0;
}

/* The program thread: SINTRAN III's lookup for the line in the TAD's session (it prints NO SUCH
 * FILE NAME itself), the run, then what the shell prints after a run (shell.c program_said: CR
 * LF after a normal end of a program found as a file; a user break's text as it is; any other
 * end's text, lines ended CR LF), then the prompt. */
static int SDLCALL prog_thread(void *data)
{
    TadUser *u = data;
    SxRunner *r = u->t->r;
    static _Thread_local char path[1024];
    static _Thread_local char why[400];
    static _Thread_local char msg[4096];
    static _Thread_local char out[8192];
    const char *args = "";
    out[0] = '\0';
    const int found = sx_session_program(r, u->prog_s, u->prog_line, path, sizeof path, &args,
                                         why, sizeof why);
    if (found < 0)
    {
        (void)snprintf(out, sizeof out, "program name: not done: %s\r\n", why);
    }
    else if (found > 0)
    {
        const int ran = (found == 2) ? sx_run_subsystem(r, u->prog_s, args, msg, sizeof msg)
                                     : sx_run_program(r, u->prog_s, path, args, msg, sizeof msg);
        if (ran == 0)
        {
            (void)snprintf(out, sizeof out, "%s", (found == 1) ? "\r\n" : "");
        }
        else if (ran == -2 && SDL_GetAtomicInt(&u->prog_escaped) != 0)
        {
            /* ESCAPE from the other system: CR LF, then the prompt (ndmonlib mon_tad_driver.h
             * MON_TAD_EV_ESCAPE_PROGRAM, nd-lang docs/measurements/tad-driver-wire-2026-12-07.md
             * section 4); the run's user-break text is not in that measured answer. */
            (void)snprintf(out, sizeof out, "\r\n");
        }
        else if (ran == -2)
        {
            (void)snprintf(out, sizeof out, "%s", msg);
        }
        else
        {
            size_t o = 0;
            for (const char *c = msg; *c != '\0' && o + 3u < sizeof out; c++)
            {
                if (*c == '\n' && (c == msg || c[-1] != '\r'))
                {
                    out[o++] = '\r';
                }
                out[o++] = *c;
            }
            if (o > 0 && out[o - 1] != '\n' && o + 3u < sizeof out)
            {
                out[o++] = '\r';
                out[o++] = '\n';
            }
            out[o] = '\0';
        }
    }
    TadTextJob tj = {u, out};
    (void)sx_kernel_call(u->t->k, prog_end_call, &tj, NULL);
    SDL_SetAtomicInt(&u->prog_running, 0); /* also when the kernel thread did not take the call */
    return 0;
}

/* The host's own thread: the program thread of the TAD is gone (joined), if it had one. */
static void prog_join(TadUser *u)
{
    if (u != NULL && u->prog != NULL)
    {
        SDL_WaitThread(u->prog, NULL);
        u->prog = NULL;
        sx_session_destroy(u->t->r, u->prog_s);
        u->prog_s = NULL;
    }
}

/* The host's own thread: start the program of j->u on its own thread. */
static void prog_start(SxTad *t, Job *j)
{
    TadUser *u = j->u;
    prog_join(u); /* the last one has ended: prog_running was 0 */
    u->t = t;
    SxSession *made = sx_session_create_tad(t->r, &u->mon, 0u, &u->prog_s);
    if (made != NULL && t->prog_start_hook != NULL)
    {
        t->prog_start_hook(t->prog_start_ctx, made);
    }
    u->prog_s = made;
    if (u->prog_s != NULL)
    {
        SDL_SetAtomicInt(&u->prog_running, 1);
        SDL_SetAtomicInt(&u->prog_escaped, 0);
        u->prog = SDL_CreateThread(prog_thread, "tad program", u);
        if (u->prog != NULL)
        {
            return;
        }
        SDL_SetAtomicInt(&u->prog_running, 0);
        sx_session_destroy(t->r, u->prog_s);
        u->prog_s = NULL;
    }
    (void)snprintf(j->out, sizeof j->out, "a TAD's program thread could not be made");
    (void)sx_kernel_call(t->k, stop_call, j, NULL);
}

static int user_call(void *arg)
{
    Job *j = arg;
    TadUser **slot = user_slot(j->t, j->lu, false);
    j->u = (slot != NULL) ? *slot : NULL;
    return 0;
}

static int free_call(void *arg)
{
    Job *j = arg;
    TadUser **slot = user_slot(j->t, j->lu, false);
    if (slot != NULL)
    {
        free(*slot);
        *slot = NULL;
    }
    return 0;
}

static int row_of(Job *j)
{
    TadUser **slot = user_slot(j->t, j->lu, false);
    return (slot != NULL) ? (*slot)->task_id : -1;
}

static int set_row_call(void *arg)
{
    Job *j = arg;
    TadUser **slot = user_slot(j->t, j->lu, false);
    if (slot != NULL)
    {
        (*slot)->task_id = j->rc;
    }
    return 0;
}

static int get_row_call(void *arg)
{
    return row_of(arg);
}

static void row_remove(SxTad *t, Job *j)
{
    int id = -1;
    (void)sx_kernel_call(t->k, get_row_call, j, &id);
    SDL_LockMutex(t->lock);
    SxTasks *tasks = t->tasks;
    SDL_UnlockMutex(t->lock);
    if (id > 0 && tasks != NULL)
    {
        (void)sx_tasks_remove(tasks, id);
    }
    j->rc = -1;
    (void)sx_kernel_call(t->k, set_row_call, j, NULL);
}

static void check_password(SxTad *t, Job *j)
{
    int rc = -1;
    if (sx_kernel_call(t->k, take_login_call, j, &rc) != 0 || rc != 0)
    {
        return;
    }
    const SxPasswordAnswer a = sx_password_check(t->r, j->user, j->password);
    sx_password_wipe(j->password, sizeof j->password);
    if (a == SX_PASSWORD_WORD_ONLY || a == SX_PASSWORD_ERROR)
    {
        (void)snprintf(j->out, sizeof j->out,
                       (a == SX_PASSWORD_ERROR)
                           ? "the password check of a TAD log-in failed (the log says why)"
                           : "a TAD log-in whose user must choose a password first: not built");
        (void)sx_kernel_call(t->k, stop_call, j, NULL);
        return;
    }
    j->right = (a == SX_PASSWORD_RIGHT || a == SX_PASSWORD_NONE);
    if (sx_kernel_call(t->k, login_done_call, j, &rc) != 0 || rc != 0 || !j->right)
    {
        return;
    }
    SDL_LockMutex(t->lock);
    SxTasks *tasks = t->tasks;
    SDL_UnlockMutex(t->lock);
    if (tasks != NULL)
    {
        char name[SX_TASK_NAME_MAX + 1];
        (void)snprintf(name, sizeof name, "Terminal %u (TAD)", (unsigned)j->lu);
        j->rc = sx_tasks_add(tasks, SX_TASK_USER, name, j->user, "shell", 0);
        (void)sx_kernel_call(t->k, set_row_call, j, NULL);
    }
}

static void handle(SxTad *t, const TadEvent *e)
{
    static Job j; /* large; only this thread uses it */
    memset(&j, 0, sizeof j);
    j.t = t;
    j.lu = e->lu;
    j.event = e->event;
    switch (e->event)
    {
    case MON_TAD_EV_CHECK:
        check_password(t, &j);
        break;
    case MON_TAD_EV_INPUT:
        (void)sx_kernel_call(t->k, user_call, &j, NULL);
        if (j.u != NULL && SDL_GetAtomicInt(&j.u->prog_running) != 0)
        {
            break; /* the program reads the line itself (ndmonlib's TAD console) */
        }
        (void)sx_kernel_call(t->k, input_call, &j, NULL);
        if (j.program)
        {
            prog_start(t, &j);
        }
        if (j.logged_out)
        {
            row_remove(t, &j);
        }
        break;
    case MON_TAD_EV_ESCAPE_PROGRAM:
        (void)sx_kernel_call(t->k, user_call, &j, NULL);
        if (j.u != NULL && SDL_GetAtomicInt(&j.u->prog_running) != 0)
        {
            /* A program runs: it stops, and its thread prints CR LF and the prompt. */
            SDL_SetAtomicInt(&j.u->prog_escaped, 1);
            sx_session_abort(j.u->prog_s);
            break;
        }
        (void)sx_kernel_call(t->k, escape_call, &j, NULL);
        break;
    case MON_TAD_EV_DISCONNECTED:
        (void)sx_kernel_call(t->k, user_call, &j, NULL);
        if (j.u != NULL && j.u->prog_s != NULL)
        {
            sx_session_abort(j.u->prog_s); /* the connection is gone: its program ends */
        }
        prog_join(j.u);
        row_remove(t, &j);
        (void)sx_kernel_call(t->k, free_call, &j, NULL);
        break;
    default:
        break; /* ENTER: the service has put the session on the list and started the log-in */
    }
}

static int SDLCALL tad_thread(void *data)
{
    SxTad *t = data;
    SDL_LockMutex(t->lock);
    for (;;)
    {
        bool step = false;
        if (t->count == 0 && !t->quit && !t->kick)
        {
            /* Nothing queued: wait until TADADM's HOLD loop is due (mon_tadadm_service_wake), an event,
             * or sx_tad_wake. The wait is asked outside the lock: it runs on the kernel thread. */
            SDL_UnlockMutex(t->lock);
            uint32_t wait_ms = 0;
            const int w = sx_tad_next_wait(t, &wait_ms);
            SDL_LockMutex(t->lock);
            if (t->count == 0 && !t->quit && !t->kick)
            {
                if (w == SX_TAD_WAIT_MS)
                {
                    step = (wait_ms == 0u) ||
                           !SDL_WaitConditionTimeout(
                               t->cond, t->lock, (Sint32)((wait_ms > 0x7FFFFFFFu) ? 0x7FFFFFFFu : wait_ms));
                }
                else
                {
                    SDL_WaitCondition(t->cond, t->lock);
                }
            }
        }
        if (t->kick)
        {
            t->kick = false;
            step = true;
        }
        if (step && !t->quit)
        {
            /* The HOLD ended, or input came while the FD waits: step TADADM's HOLD loop. */
            SDL_UnlockMutex(t->lock);
            sx_tad_tick(t);
            SDL_LockMutex(t->lock);
        }
        if (t->quit)
        {
            break;
        }
        if (t->count == 0)
        {
            continue;
        }
        const TadEvent e = t->queue[t->head];
        t->head = (t->head + 1u) % TAD_QUEUE;
        t->count--;
        t->busy = true;
        SDL_UnlockMutex(t->lock);
        handle(t, &e);
        SDL_LockMutex(t->lock);
        t->busy = false;
        SDL_BroadcastCondition(t->cond);
    }
    SDL_UnlockMutex(t->lock);
    return 0;
}

/* ---- the API ---- */

SxTad *sx_tad_create(SxRunner *r)
{
    if (r == NULL)
    {
        return NULL;
    }
    SxTad *t = calloc(1, sizeof *t);
    if (t == NULL)
    {
        return NULL;
    }
    t->r = r;
    t->k = sx_runner_kernel(r);
    t->lock = SDL_CreateMutex();
    t->cond = SDL_CreateCondition();
    if (t->lock != NULL && t->cond != NULL)
    {
        t->thread = SDL_CreateThread(tad_thread, "tadadm", t);
    }
    if (t->thread == NULL)
    {
        SDL_DestroyCondition(t->cond);
        SDL_DestroyMutex(t->lock);
        free(t);
        return NULL;
    }
    sx_kernel_set_after(t->k, after_call, t);
    return t;
}

typedef struct
{
    SxTad *t;
    TadUser **users;
} UsersJob;

/* On the kernel thread: a copy of the TAD records list. */
static int users_call(void *arg)
{
    UsersJob *j = arg;
    memcpy(j->users, j->t->users, sizeof j->t->users);
    return 0;
}

static int end_all_call(void *arg)
{
    SxTad *t = arg;
    if (t->running)
    {
        mon_tadadm_service_stop(&t->svc);
        t->running = false;
    }
    for (size_t i = 0; i < MON_TAD_LINKS; i++)
    {
        if (t->users[i] != NULL)
        {
            mon_session_end(&t->users[i]->mon);
            mon_session_remove(&t->users[i]->mon);
            free(t->users[i]);
            t->users[i] = NULL;
        }
    }
    return 0;
}

void sx_tad_destroy(SxTad *t)
{
    if (t == NULL)
    {
        return;
    }
    sx_kernel_set_after(t->k, NULL, NULL);
    SDL_LockMutex(t->lock);
    t->quit = true;
    SDL_BroadcastCondition(t->cond);
    SDL_UnlockMutex(t->lock);
    SDL_WaitThread(t->thread, NULL);
    /* Every TAD program ends before the records go (their threads use them). */
    TadUser *users[MON_TAD_LINKS];
    (void)sx_kernel_call(t->k, users_call, &(UsersJob){t, users}, NULL);
    for (size_t i = 0; i < MON_TAD_LINKS; i++)
    {
        if (users[i] != NULL && users[i]->prog_s != NULL)
        {
            sx_session_abort(users[i]->prog_s);
        }
        prog_join(users[i]);
    }
    (void)sx_kernel_call(t->k, end_all_call, t, NULL);
    SDL_DestroyCondition(t->cond);
    SDL_DestroyMutex(t->lock);
    free(t);
}

void sx_tad_set_tasks(SxTad *t, SxTasks *tasks)
{
    if (t == NULL)
    {
        return;
    }
    SDL_LockMutex(t->lock);
    t->tasks = tasks;
    SDL_UnlockMutex(t->lock);
}

static int command_call(void *arg)
{
    Job *j = arg;
    return command_core(j->t, j->command, j->params, j->out, sizeof j->out);
}

bool sx_tad_carries(const char *command)
{
    return command != NULL && (strcmp(command, "START-TADADM") == 0 ||
                               strcmp(command, "STOP-TADADM") == 0 || strcmp(command, "TADADM") == 0);
}

int sx_tad_command(SxTad *t, const char *command, const char *params, char *out, size_t outn)
{
    if (command == NULL || out == NULL || outn == 0)
    {
        return -1;
    }
    if (!sx_tad_carries(command))
    {
        return 1;
    }
    if (t == NULL)
    {
        (void)snprintf(out, outn, "TADADM is not in this sintranx");
        return -1;
    }
    Job *j = calloc(1, sizeof *j);
    if (j == NULL)
    {
        (void)snprintf(out, outn, "no memory");
        return -1;
    }
    j->t = t;
    j->command = command;
    j->params = (params != NULL) ? params : "";
    int rc = -1;
    if (sx_kernel_call(t->k, command_call, j, &rc) != 0)
    {
        (void)snprintf(j->out, sizeof j->out, "the kernel thread did not take the call");
        rc = -1;
    }
    (void)snprintf(out, outn, "%s", j->out);
    free(j);
    /* START-TADADM starts the HOLD loop: the own thread asks again when it is due. */
    sx_tad_wake(t);
    return rc;
}

static int running_call(void *arg)
{
    return ((SxTad *)arg)->running ? 1 : 0;
}

bool sx_tad_running(SxTad *t)
{
    int rc = 0;
    return t != NULL && sx_kernel_call(t->k, running_call, t, &rc) == 0 && rc == 1;
}

static int stop_text_call(void *arg)
{
    Job *j = arg;
    (void)snprintf(j->out, sizeof j->out, "%s", j->t->stop);
    return 0;
}

void sx_tad_stop_text(SxTad *t, char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return;
    }
    out[0] = '\0';
    Job *j = (t != NULL) ? calloc(1, sizeof *j) : NULL;
    if (j == NULL)
    {
        return;
    }
    j->t = t;
    if (sx_kernel_call(t->k, stop_text_call, j, NULL) == 0)
    {
        (void)snprintf(out, n, "%s", j->out);
    }
    free(j);
}

void sx_tad_settle(SxTad *t)
{
    if (t == NULL)
    {
        return;
    }
    SDL_LockMutex(t->lock);
    while (t->count > 0 || t->busy)
    {
        SDL_WaitCondition(t->cond, t->lock);
    }
    SDL_UnlockMutex(t->lock);
}

/* ---- TADADM's HOLD loop (mon_tadadm_service_tick) ---- */

typedef struct
{
    SxTad *t;
    SxTadClock fn;
    void *ctx;
    bool started;
    int counter;
    uint32_t hold_end_ms;
} ClockJob;

static int set_clock_call(void *arg)
{
    ClockJob *c = arg;
    c->t->clock = c->fn;
    c->t->clock_ctx = c->ctx;
    return 0;
}

void sx_tad_set_clock(SxTad *t, SxTadClock fn, void *ctx)
{
    if (t == NULL)
    {
        return;
    }
    ClockJob c = {t, fn, ctx, false, 0, 0};
    (void)sx_kernel_call(t->k, set_clock_call, &c, NULL);
}

/* Kernel thread: the step with the host clock. ndmonlib takes 32-bit milliseconds and compares
 * them with wrap-around (mon_tadadm_service.c), so the low 32 bits of the 64-bit clock are given. */
static int tick_call(void *arg)
{
    SxTad *t = arg;
    if (!t->running)
    {
        return 0;
    }
    const uint64_t now = (t->clock != NULL) ? t->clock(t->clock_ctx) : SDL_GetTicks();
    const char *why = NULL;
    if (mon_tadadm_service_tick(&t->svc, (uint32_t)now, &why) != MON_TADADM_OK)
    {
        stop_by_name(t, "TADADM's HOLD loop", why);
    }
    return 0;
}

void sx_tad_tick(SxTad *t)
{
    if (t != NULL)
    {
        (void)sx_kernel_call(t->k, tick_call, t, NULL);
    }
}

typedef struct
{
    SxTad *t;
    int kind;
    uint32_t wait_ms;
} WaitJob;

/* Kernel thread: the time to the next step, by the same clock as tick_call. */
static int wait_call(void *arg)
{
    WaitJob *w = arg;
    SxTad *t = w->t;
    w->kind = SX_TAD_WAIT_NONE;
    w->wait_ms = 0u;
    if (!t->running)
    {
        return 0;
    }
    const uint32_t now = (uint32_t)((t->clock != NULL) ? t->clock(t->clock_ctx) : SDL_GetTicks());
    uint32_t due = now;
    switch (mon_tadadm_service_wake(&t->svc, now, &due))
    {
    case MON_TADADM_WAKE_AT:
    {
        const int32_t d = (int32_t)(due - now);
        w->kind = SX_TAD_WAIT_MS;
        w->wait_ms = (d > 0) ? (uint32_t)d : 0u;
        break;
    }
    case MON_TADADM_WAKE_ON_ACK:
        w->kind = SX_TAD_WAIT_ACK;
        break;
    default:
        break;
    }
    return 0;
}

int sx_tad_next_wait(SxTad *t, uint32_t *wait_ms)
{
    WaitJob w = {t, SX_TAD_WAIT_NONE, 0u};
    if (t != NULL)
    {
        (void)sx_kernel_call(t->k, wait_call, &w, NULL);
    }
    if (wait_ms != NULL)
    {
        *wait_ms = w.wait_ms;
    }
    return w.kind;
}

void sx_tad_wake(SxTad *t)
{
    if (t == NULL)
    {
        return;
    }
    SDL_LockMutex(t->lock);
    t->kick = true;
    SDL_BroadcastCondition(t->cond); /* sx_tad_settle waits on it too */
    SDL_UnlockMutex(t->lock);
}

static int poll_state_call(void *arg)
{
    ClockJob *c = arg;
    c->started = c->t->svc.poll_started;
    c->counter = c->t->svc.poll_counter;
    c->hold_end_ms = c->t->svc.hold_end_ms;
    return 0;
}

void sx_tad_poll_state(SxTad *t, bool *started, int *counter, uint32_t *hold_end_ms)
{
    ClockJob c = {t, NULL, NULL, false, 0, 0};
    if (t != NULL)
    {
        (void)sx_kernel_call(t->k, poll_state_call, &c, NULL);
    }
    *started = c.started;
    *counter = c.counter;
    *hold_end_ms = c.hold_end_ms;
}

void sx_tad_set_prog_start_hook(SxTad *t, void (*fn)(void *ctx, SxSession *s), void *ctx)
{
    if (t != NULL)
    {
        t->prog_start_hook = fn;
        t->prog_start_ctx = ctx;
    }
}
