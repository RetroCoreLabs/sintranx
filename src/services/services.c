/*
 * services.c - the service manager (services.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "services.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#define WHERE_MAX   24
#define PROBLEM_MAX 512 /* the ssh server's refusal for a port below 1024 is 200 */

_Static_assert(SX_SERVICES_MAX <= 32, "the ring search keeps the services seen in 32 bits");

typedef struct
{
    SxServiceRecord record;
    SxServiceOps ops;
    SxServiceState state;
    char where[WHERE_MAX];
    char problem[PROBLEM_MAX]; /* why its last start was refused, or why it ended; "" none */
    bool ended;                /* problem says why it ended by itself (sx_services_ended) */
    bool boot_once;            /* start at this boot as if BOOT (sx_services_boot_once) */
    int task_id;               /* its row in the task list; -1 none */
} Service;

struct SxServices
{
    SDL_Mutex *lock;
    SxTasks *tasks;
    Service table[SX_SERVICES_MAX];
    size_t count;
    size_t started; /* starts that worked, ever: sx_services_boot counts with it */
    SxServiceStore store;
    bool has_store;
};

static const char *const STATE_NAMES[] = {"stopped", "running", "stopping"};

const char *sx_service_start_word(SxServiceStart start)
{
    switch (start)
    {
    case SX_SERVICE_MANUAL:
        return "manual";
    case SX_SERVICE_BOOT:
        return "boot";
    case SX_SERVICE_DISABLED:
        return "disabled";
    default:
        return "?";
    }
}

/* A service name: 1 to SX_SERVICE_NAME_MAX of A to Z and 0 to 9 (an RT name, RTG 2928). */
static bool name_ok(const char *name, size_t room)
{
    const size_t n = strnlen(name, room);
    if (n == 0 || n > SX_SERVICE_NAME_MAX)
    {
        return false;
    }
    for (size_t i = 0; i < n; i++)
    {
        const char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
        {
            return false;
        }
    }
    return true;
}

/* The AFTER list of a record: names, not itself, none twice. */
static int after_check(const SxServiceRecord *r, char *why, size_t whyn)
{
    if (r->after_count > SX_SERVICE_AFTER_MAX)
    {
        (void)snprintf(why, whyn, "service %s: at most %d services in AFTER", r->name,
                       SX_SERVICE_AFTER_MAX);
        return -1;
    }
    for (size_t i = 0; i < r->after_count; i++)
    {
        if (!name_ok(r->after[i], sizeof r->after[i]))
        {
            (void)snprintf(why, whyn, "service %s: AFTER %.8s is not a service name (A to Z, 0 to "
                           "9, 1 to %d)", r->name, r->after[i], SX_SERVICE_NAME_MAX);
            return -1;
        }
        if (strcmp(r->after[i], r->name) == 0)
        {
            (void)snprintf(why, whyn, "service %s: it cannot wait for itself", r->name);
            return -1;
        }
        for (size_t j = 0; j < i; j++)
        {
            if (strcmp(r->after[i], r->after[j]) == 0)
            {
                (void)snprintf(why, whyn, "service %s: %s is in AFTER twice", r->name,
                               r->after[i]);
                return -1;
            }
        }
    }
    return 0;
}

static int settings_check(const SxServiceRecord *r, char *why, size_t whyn);

int sx_service_record_check(const SxServiceRecord *r, char *why, size_t whyn)
{
    if (r == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (strnlen(r->name, sizeof r->name) == 0 ||
        strnlen(r->name, sizeof r->name) > SX_SERVICE_NAME_MAX)
    {
        (void)snprintf(why, whyn, "a service's name has 1 to %d characters",
                       SX_SERVICE_NAME_MAX);
        return -1;
    }
    if (!name_ok(r->name, sizeof r->name))
    {
        (void)snprintf(why, whyn, "service %s: a name has only A to Z and 0 to 9", r->name);
        return -1;
    }
    if (r->what[0] == '\0')
    {
        (void)snprintf(why, whyn, "service %s: no name for its row in the task list", r->name);
        return -1;
    }
    if (r->start != SX_SERVICE_MANUAL && r->start != SX_SERVICE_BOOT &&
        r->start != SX_SERVICE_DISABLED)
    {
        (void)snprintf(why, whyn, "service %s: an unknown start", r->name);
        return -1;
    }
    return (after_check(r, why, whyn) != 0) ? -1 : settings_check(r, why, whyn);
}

/* Printable text (space to ~), at most max characters. */
static bool text_ok(const char *t, size_t max)
{
    size_t n = 0;
    for (; t[n] != '\0'; n++)
    {
        if (n >= max || t[n] < ' ' || t[n] > '~')
        {
            return false;
        }
    }
    return true;
}

/* A parameter name in small letters into out; false when it is not 1 to MAX of a-z 0-9 - _. */
static bool param_name(const char *name, char out[SX_SERVICE_PARAM_NAME_MAX + 1])
{
    size_t n = 0;
    for (; name != NULL && name[n] != '\0'; n++)
    {
        const char c = (char)SDL_tolower(name[n]);
        if (n >= SX_SERVICE_PARAM_NAME_MAX ||
            !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
        {
            return false;
        }
        out[n] = c;
    }
    out[n] = '\0';
    return n > 0;
}

const char *sx_service_param(const SxServiceRecord *r, const char *name)
{
    char key[SX_SERVICE_PARAM_NAME_MAX + 1];
    if (r == NULL || !param_name(name, key))
    {
        return NULL;
    }
    for (size_t i = 0; i < r->param_count && i < SX_SERVICE_PARAMS_MAX; i++)
    {
        if (strcmp(r->params[i].name, key) == 0)
        {
            return r->params[i].value;
        }
    }
    return NULL;
}

int sx_service_param_set(SxServiceRecord *r, const char *name, const char *value, char *why,
                         size_t whyn)
{
    char key[SX_SERVICE_PARAM_NAME_MAX + 1];
    if (r == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    if (!param_name(name, key))
    {
        (void)snprintf(why, whyn, "a parameter's name has 1 to %d of a to z, 0 to 9, - and _",
                       SX_SERVICE_PARAM_NAME_MAX);
        return -1;
    }
    if (value == NULL || !text_ok(value, SX_SERVICE_PARAM_VALUE_MAX))
    {
        (void)snprintf(why, whyn, "parameter %s: a value is at most %d printable characters", key,
                       SX_SERVICE_PARAM_VALUE_MAX);
        return -1;
    }
    size_t at = 0;
    while (at < r->param_count && strcmp(r->params[at].name, key) != 0)
    {
        at++;
    }
    if (value[0] == '\0')
    {
        for (size_t i = at; i + 1 < r->param_count; i++)
        {
            r->params[i] = r->params[i + 1];
        }
        r->param_count -= (at < r->param_count) ? 1u : 0u;
        return 0;
    }
    if (at == r->param_count && r->param_count >= SX_SERVICE_PARAMS_MAX)
    {
        (void)snprintf(why, whyn, "a service has at most %d parameters", SX_SERVICE_PARAMS_MAX);
        return -1;
    }
    (void)snprintf(r->params[at].name, sizeof r->params[at].name, "%s", key);
    (void)snprintf(r->params[at].value, sizeof r->params[at].value, "%s", value);
    r->param_count += (at == r->param_count) ? 1u : 0u;
    return 0;
}

/* The parameters and comment of a record: names good and none twice, values and comment text. */
static int settings_check(const SxServiceRecord *r, char *why, size_t whyn)
{
    if (r->param_count > SX_SERVICE_PARAMS_MAX)
    {
        (void)snprintf(why, whyn, "service %s: more than %d parameters", r->name,
                       SX_SERVICE_PARAMS_MAX);
        return -1;
    }
    for (size_t i = 0; i < r->param_count; i++)
    {
        char key[SX_SERVICE_PARAM_NAME_MAX + 1];
        bool ok = param_name(r->params[i].name, key) && strcmp(key, r->params[i].name) == 0 &&
                  r->params[i].value[0] != '\0' &&
                  text_ok(r->params[i].value, SX_SERVICE_PARAM_VALUE_MAX);
        for (size_t j = 0; ok && j < i; j++)
        {
            ok = strcmp(r->params[j].name, r->params[i].name) != 0;
        }
        if (!ok)
        {
            (void)snprintf(why, whyn, "service %s: parameter %s is bad or there twice", r->name,
                           r->params[i].name);
            return -1;
        }
    }
    if (!text_ok(r->comment, SX_SERVICE_COMMENT_MAX))
    {
        (void)snprintf(why, whyn, "service %s: a comment is at most %d printable characters",
                       r->name, SX_SERVICE_COMMENT_MAX);
        return -1;
    }
    return 0;
}

SxServices *sx_services_create(SxTasks *tasks)
{
    SxServices *s = SDL_calloc(1, sizeof *s);
    if (s == NULL)
    {
        return NULL;
    }
    s->lock = SDL_CreateMutex();
    if (s->lock == NULL)
    {
        SDL_free(s);
        return NULL;
    }
    s->tasks = tasks;
    return s;
}

void sx_services_destroy(SxServices *s)
{
    if (s == NULL)
    {
        return;
    }
    for (size_t i = 0; i < s->count; i++)
    {
        (void)sx_tasks_remove(s->tasks, s->table[i].task_id); /* -1: it had none */
    }
    SDL_DestroyMutex(s->lock);
    SDL_free(s);
}

void sx_services_set_store(SxServices *s, const SxServiceStore *store)
{
    if (s == NULL)
    {
        return;
    }
    SDL_LockMutex(s->lock);
    s->has_store = store != NULL && store->save != NULL;
    s->store = s->has_store ? *store : (SxServiceStore){0};
    SDL_UnlockMutex(s->lock);
}

/* The service of that name; NULL none. With the lock held. */
static Service *find(SxServices *s, const char *name)
{
    for (size_t i = 0; i < s->count; i++)
    {
        if (name != NULL && strcmp(s->table[i].record.name, name) == 0)
        {
            return &s->table[i];
        }
    }
    return NULL;
}

/* Its row's text: the state, and where while it runs. With the lock held. */
static void show(SxServices *s, Service *v)
{
    char what[SX_TASK_WHAT_MAX + 1];
    if (v->state == SX_SERVICE_RUNNING && v->where[0] != '\0')
    {
        (void)snprintf(what, sizeof what, "running %.15s", v->where);
    }
    else
    {
        (void)snprintf(what, sizeof what, "%s", STATE_NAMES[v->state]);
    }
    (void)sx_tasks_set_what(s->tasks, v->task_id, what); /* -1: no list */
}

int sx_services_add(SxServices *s, const SxServiceRecord *r, const SxServiceOps *ops, char *why,
                    size_t whyn)
{
    if (s == NULL || ops == NULL || ops->start == NULL || ops->stop == NULL ||
        sx_service_record_check(r, why, whyn) != 0)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    int rc = -1;
    if (find(s, r->name) != NULL)
    {
        (void)snprintf(why, whyn, "service %s is there already", r->name);
    }
    else if (s->count >= SX_SERVICES_MAX)
    {
        (void)snprintf(why, whyn, "no room for service %s", r->name);
    }
    else
    {
        Service *v = &s->table[s->count++];
        SDL_zerop(v);
        v->record = *r;
        v->ops = *ops;
        v->state = SX_SERVICE_STOPPED;
        v->task_id = sx_tasks_add(s->tasks, SX_TASK_SERVICE, r->what, "", "stopped", 0);
        rc = 0;
    }
    SDL_UnlockMutex(s->lock);
    return rc;
}

/* Whether a user may stop and start services. */
static bool may(const char *user, const char *name, char *why, size_t whyn)
{
    if (user != NULL && SDL_strcasecmp(user, SX_SERVICES_ADMIN) == 0)
    {
        return true;
    }
    (void)snprintf(why, whyn, "only %s may stop, start and change service %s", SX_SERVICES_ADMIN,
                   (name != NULL) ? name : "");
    return false;
}

/* ---- AFTER: rings ---- */

/* Is there a way along AFTERs from service at back to service target? path gets the services on
 * the way, len how many. seen: the services already looked at. With the lock held. Depth is at
 * most SX_SERVICES_MAX, as each service is entered once. */
static bool ring_walk(SxServices *s, size_t at, size_t target, size_t *path, size_t depth,
                      size_t *len, uint32_t *seen)
{
    path[depth] = at;
    *seen |= (uint32_t)1u << at;
    const SxServiceRecord *r = &s->table[at].record;
    for (size_t i = 0; i < r->after_count; i++)
    {
        const Service *d = find(s, r->after[i]);
        if (d == NULL)
        {
            continue;
        }
        const size_t di = (size_t)(d - s->table);
        if (di == target)
        {
            *len = depth + 1;
            return true;
        }
        if ((*seen & ((uint32_t)1u << di)) == 0u && depth + 1 < SX_SERVICES_MAX &&
            ring_walk(s, di, target, path, depth + 1, len, seen))
        {
            return true;
        }
    }
    return false;
}

/* The ring of AFTERs through service i, written "E -> F -> E"; false when it is in none. With
 * the lock held. */
static bool ring_text(SxServices *s, size_t i, char *out, size_t n)
{
    size_t path[SX_SERVICES_MAX];
    size_t len = 0;
    uint32_t seen = 0;
    if (!ring_walk(s, i, i, path, 0, &len, &seen))
    {
        return false;
    }
    size_t used = 0;
    out[0] = '\0';
    for (size_t k = 0; k < len && used < n; k++)
    {
        const int w = snprintf(out + used, n - used, "%s -> ", s->table[path[k]].record.name);
        used = (w > 0) ? used + (size_t)w : used;
    }
    if (used < n)
    {
        (void)snprintf(out + used, n - used, "%s", s->table[i].record.name);
    }
    return true;
}

/* Why service v cannot start because of its record: DISABLED, in a ring, an AFTER missing or
 * DISABLED. "" when it can. With the lock held. */
static void record_problem(SxServices *s, Service *v, char *out, size_t n)
{
    char ring[PROBLEM_MAX / 2];
    out[0] = '\0';
    if (v->record.start == SX_SERVICE_DISABLED)
    {
        (void)snprintf(out, n, "service %s is disabled", v->record.name);
        return;
    }
    if (ring_text(s, (size_t)(v - s->table), ring, sizeof ring))
    {
        (void)snprintf(out, n, "service %s is in a ring of AFTERs: %s", v->record.name, ring);
        return;
    }
    for (size_t i = 0; i < v->record.after_count; i++)
    {
        const Service *d = find(s, v->record.after[i]);
        if (d == NULL || d->record.start == SX_SERVICE_DISABLED)
        {
            (void)snprintf(out, n, "service %s needs %s, which is %s", v->record.name,
                           v->record.after[i], (d == NULL) ? "not there" : "disabled");
            return;
        }
    }
}

/* ---- start ---- */

/* Start one, the right to do so and its AFTERs already seen to. */
static int start_one(SxServices *s, const char *name, char *why, size_t whyn)
{
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    if (v == NULL || v->state != SX_SERVICE_STOPPED)
    {
        (void)snprintf(why, whyn, (v == NULL) ? "no service %s" : "service %s is not stopped",
                       (name != NULL) ? name : "");
        SDL_UnlockMutex(s->lock);
        return -1;
    }
    /* Marked stopping while it starts, so that no second start or stop comes in between; the
     * table does not move, as services are never removed. */
    v->state = SX_SERVICE_STOPPING;
    const SxServiceOps ops = v->ops;
    SDL_UnlockMutex(s->lock);
    char where[WHERE_MAX] = "";
    /* The refusal into a buffer as big as the problem kept, not the caller's, so the service's
     * problem is whole even when the caller's why is small. */
    char refused[PROBLEM_MAX] = "";
    const int rc = ops.start(ops.ctx, where, sizeof where, refused, sizeof refused);
    (void)snprintf(why, whyn, "%s", refused);
    SDL_LockMutex(s->lock);
    v->state = (rc == 0) ? SX_SERVICE_RUNNING : SX_SERVICE_STOPPED;
    (void)snprintf(v->where, sizeof v->where, "%s", (rc == 0) ? where : "");
    (void)snprintf(v->problem, sizeof v->problem, "%s", (rc == 0) ? "" : refused);
    v->ended = false;
    s->started += (rc == 0) ? 1u : 0u;
    show(s, v);
    SDL_UnlockMutex(s->lock);
    if (rc == 0)
    {
        (void)snprintf(why, whyn, "started %s", where);
    }
    return rc;
}

/* Keep a refusal as the service's problem and give it as why. */
static int refuse(SxServices *s, const char *name, const char *problem, char *why, size_t whyn)
{
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    if (v != NULL)
    {
        (void)snprintf(v->problem, sizeof v->problem, "%s", problem);
        v->ended = false;
    }
    SDL_UnlockMutex(s->lock);
    (void)snprintf(why, whyn, "%s", problem);
    return -1;
}

/* Start a service after its AFTERs, which are started first when stopped. top: the service
 * asked for, which must be stopped; an AFTER that runs already is fine. */
static int start_tree(SxServices *s, const char *name, bool top, size_t depth, char *why,
                      size_t whyn)
{
    char problem[PROBLEM_MAX] = "";
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    if (v == NULL || (!top && v->state == SX_SERVICE_RUNNING))
    {
        (void)snprintf(why, whyn, (v == NULL) ? "no service %s" : "service %s runs",
                       (name != NULL) ? name : "");
        SDL_UnlockMutex(s->lock);
        return (v == NULL) ? -1 : 0;
    }
    record_problem(s, v, problem, sizeof problem);
    const SxServiceRecord r = v->record;
    SDL_UnlockMutex(s->lock);
    if (problem[0] != '\0')
    {
        return refuse(s, name, problem, why, whyn);
    }
    for (size_t i = 0; i < r.after_count; i++)
    {
        char sub[PROBLEM_MAX] = "";
        /* depth: no ring is left here (record_problem), so this ends within the table. */
        if (depth >= SX_SERVICES_MAX ||
            start_tree(s, r.after[i], false, depth + 1, sub, sizeof sub) != 0)
        {
            (void)snprintf(problem, sizeof problem, "service %s needs %s, which did not start: "
                           "%.100s", r.name, r.after[i], sub);
            return refuse(s, name, problem, why, whyn);
        }
    }
    return start_one(s, name, why, whyn);
}

/* Order two names for the boot (qsort). */
static int by_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

size_t sx_services_boot(SxServices *s)
{
    if (s == NULL)
    {
        return 0;
    }
    char names[SX_SERVICES_MAX][SX_SERVICE_NAME_MAX + 1];
    size_t n = 0;
    SDL_LockMutex(s->lock);
    const size_t before = s->started;
    for (size_t i = 0; i < s->count; i++)
    {
        const Service *v = &s->table[i];
        if (v->record.start == SX_SERVICE_BOOT || v->boot_once)
        {
            (void)snprintf(names[n++], sizeof names[0], "%s", v->record.name);
        }
    }
    SDL_UnlockMutex(s->lock);
    qsort(names, n, sizeof names[0], by_name);
    for (size_t i = 0; i < n; i++)
    {
        char why[PROBLEM_MAX] = "";
        if (start_tree(s, names[i], false, 0, why, sizeof why) != 0)
        {
            SDL_Log("service %s: not started: %s", names[i], why);
        }
    }
    SDL_LockMutex(s->lock);
    const size_t started = s->started - before;
    SDL_UnlockMutex(s->lock);
    return started;
}

/* record_problem for v and, through its AFTERs, every service it waits for: a DISABLED one
 * deeper down refuses it too. With the lock held. depth: record_problem has ruled out a ring
 * before the AFTERs are walked, so this ends within the table. */
static void tree_problem(SxServices *s, Service *v, size_t depth, char *out, size_t n)
{
    record_problem(s, v, out, n);
    for (size_t i = 0; out[0] == '\0' && i < v->record.after_count && depth < SX_SERVICES_MAX;
         i++)
    {
        Service *d = find(s, v->record.after[i]);
        char sub[PROBLEM_MAX] = "";
        tree_problem(s, d, depth + 1, sub, sizeof sub); /* d is there: record_problem saw it */
        if (sub[0] != '\0')
        {
            (void)snprintf(out, n, "service %s needs %s: %.150s", v->record.name,
                           v->record.after[i], sub);
        }
    }
}

int sx_services_boot_once(SxServices *s, const char *name, char *why, size_t whyn)
{
    if (s == NULL || name == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    why[0] = '\0';
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    if (v == NULL)
    {
        (void)snprintf(why, whyn, "no service %s", name);
    }
    else
    {
        tree_problem(s, v, 0, why, whyn);
    }
    if (v != NULL && why[0] == '\0')
    {
        v->boot_once = true;
    }
    SDL_UnlockMutex(s->lock);
    return (why[0] == '\0') ? 0 : -1;
}

int sx_services_options(int argc, char *const argv[], char names[][SX_SERVICE_NAME_MAX + 1],
                        size_t max, size_t *count, char *why, size_t whyn)
{
    static const char OPTION[] = "--start-service";
    if (argv == NULL || names == NULL || count == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    *count = 0;
    why[0] = '\0';
    for (int i = 1; i < argc; i++)
    {
        char name[SX_SERVICE_NAME_MAX + 2] = "";
        const char *a = argv[i];
        const char *value = NULL;
        if (strcmp(a, "--ssh") == 0 || strcmp(a, "--ssh-port") == 0 ||
            strcmp(a, "--ssh-address") == 0)
        {
            value = "SSH"; /* --ssh is --start-service=SSH; the other two start it too */
        }
        else if (strncmp(a, OPTION, sizeof OPTION - 1) == 0 &&
                 (a[sizeof OPTION - 1] == '=' || a[sizeof OPTION - 1] == '\0'))
        {
            if (a[sizeof OPTION - 1] == '\0')
            {
                (void)snprintf(why, whyn, "%s: give the service as %s=NAME", OPTION, OPTION);
                return -1;
            }
            value = a + sizeof OPTION;
        }
        if (value == NULL)
        {
            continue;
        }
        const size_t len = strlen(value);
        for (size_t k = 0; k < len && k < sizeof name - 1; k++)
        {
            const char c = value[k];
            name[k] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
        }
        if (len > SX_SERVICE_NAME_MAX || !name_ok(name, sizeof name))
        {
            (void)snprintf(why, whyn, "%s=%.40s: not a service name (1 to %d of A to Z and 0 to 9)",
                           OPTION, value, SX_SERVICE_NAME_MAX);
            return -1;
        }
        bool twice = false;
        for (size_t k = 0; k < *count; k++)
        {
            twice = twice || (strcmp(names[k], name) == 0);
        }
        if (twice)
        {
            continue;
        }
        if (*count >= max)
        {
            (void)snprintf(why, whyn, "%s: more than %zu services", OPTION, max);
            return -1;
        }
        memcpy(names[*count], name, SX_SERVICE_NAME_MAX + 1); /* name_ok: at most 7 and a zero */
        (*count)++;
    }
    return 0;
}

const char *sx_services_options_help(void)
{
    return "  --start-service=NAME  start service NAME (and the services it needs first) for this\n"
           "                        run; its record is not changed. May be given more than once.\n"
           "                        Refused by name: an unknown service, one whose record says\n"
           "                        DISABLED, one that needs a DISABLED service.\n"
           "  --ssh                 the same as --start-service=SSH (the ssh server, on the port\n"
           "                        and address saved in SINTRANX/services/SSH.json)\n"
           "  --ssh-port N          the ssh server on port N; starts it as --ssh does\n"
           "  --ssh-address A       the ssh server on address A; starts it as --ssh does\n";
}

int sx_services_start(SxServices *s, const char *name, const char *user, char *why, size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || !may(user, name, why, whyn))
    {
        return -1;
    }
    SxServiceState st = SX_SERVICE_STOPPED;
    if (sx_services_state(s, name, &st) != 0 || st != SX_SERVICE_STOPPED)
    {
        return start_one(s, name, why, whyn); /* says which */
    }
    return start_tree(s, name, true, 0, why, whyn);
}

size_t sx_services_users(SxServices *s, const char *name, char *names, size_t size)
{
    if (names == NULL || size == 0)
    {
        return 0;
    }
    names[0] = '\0';
    if (s == NULL)
    {
        return 0;
    }
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    const SxServiceOps ops = (v != NULL) ? v->ops : (SxServiceOps){0};
    const bool running = v != NULL && v->state == SX_SERVICE_RUNNING;
    SDL_UnlockMutex(s->lock);
    return (running && ops.users != NULL) ? ops.users(ops.ctx, names, size) : 0;
}

/* ---- stop ---- */

/* Mark in out the running services that depend on service i, also through others. With the
 * lock held. */
static void mark_dependants(SxServices *s, size_t i, bool out[SX_SERVICES_MAX])
{
    memset(out, 0, sizeof(bool) * SX_SERVICES_MAX);
    bool more = true;
    while (more)
    {
        more = false;
        for (size_t k = 0; k < s->count; k++)
        {
            const Service *v = &s->table[k];
            for (size_t a = 0; !out[k] && k != i && v->state == SX_SERVICE_RUNNING &&
                               a < v->record.after_count;
                 a++)
            {
                const Service *d = find(s, v->record.after[a]);
                const size_t di = (d != NULL) ? (size_t)(d - s->table) : SX_SERVICES_MAX;
                if (di == i || (di < SX_SERVICES_MAX && out[di]))
                {
                    out[k] = true;
                    more = true;
                }
            }
        }
    }
}

size_t sx_services_dependants(SxServices *s, const char *name, char *names, size_t size)
{
    if (names == NULL || size == 0)
    {
        return 0;
    }
    names[0] = '\0';
    if (s == NULL)
    {
        return 0;
    }
    size_t count = 0;
    size_t used = 0;
    bool marks[SX_SERVICES_MAX];
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    if (v != NULL)
    {
        mark_dependants(s, (size_t)(v - s->table), marks);
        for (size_t k = 0; k < s->count; k++)
        {
            if (marks[k])
            {
                const int w = snprintf(names + used, size - used, "%s%s",
                                       (count > 0) ? ", " : "", s->table[k].record.name);
                used = (w > 0 && (size_t)w < size - used) ? used + (size_t)w : used;
                count++;
            }
        }
    }
    SDL_UnlockMutex(s->lock);
    return count;
}

int sx_services_stop_begin(SxServices *s, const char *name, const char *user, char *why,
                           size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || !may(user, name, why, whyn))
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    int rc = -1;
    if (v == NULL || v->state != SX_SERVICE_RUNNING)
    {
        (void)snprintf(why, whyn, (v == NULL) ? "no service %s" : "service %s is not running",
                       (name != NULL) ? name : "");
    }
    else
    {
        bool marks[SX_SERVICES_MAX];
        mark_dependants(s, (size_t)(v - s->table), marks);
        for (size_t k = 0; k < s->count; k++)
        {
            if (marks[k] || &s->table[k] == v)
            {
                s->table[k].state = SX_SERVICE_STOPPING;
                show(s, &s->table[k]);
            }
        }
        rc = 0;
    }
    SDL_UnlockMutex(s->lock);
    return rc;
}

/* Stop a stopping service after the stopping services that depend on it. depth: no ring can be
 * here (refused at every start and change), so it ends within the table. */
static void stop_tree(SxServices *s, const char *name, const char *text, size_t depth)
{
    char kids[SX_SERVICES_MAX][SX_SERVICE_NAME_MAX + 1];
    size_t n = 0;
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    const bool stopping = v != NULL && v->state == SX_SERVICE_STOPPING;
    for (size_t k = 0; stopping && k < s->count; k++)
    {
        const Service *d = &s->table[k];
        for (size_t a = 0; d != v && d->state == SX_SERVICE_STOPPING && a < d->record.after_count;
             a++)
        {
            if (strcmp(d->record.after[a], name) == 0)
            {
                (void)snprintf(kids[n++], sizeof kids[0], "%s", d->record.name);
                break;
            }
        }
    }
    SDL_UnlockMutex(s->lock);
    if (!stopping)
    {
        return;
    }
    for (size_t i = 0; i < n && depth < SX_SERVICES_MAX; i++)
    {
        stop_tree(s, kids[i], text, depth + 1);
    }
    SDL_LockMutex(s->lock);
    const SxServiceOps ops = v->ops;
    SDL_UnlockMutex(s->lock);
    ops.stop(ops.ctx, text);
    SDL_LockMutex(s->lock);
    v->state = SX_SERVICE_STOPPED;
    v->where[0] = '\0';
    show(s, v);
    SDL_UnlockMutex(s->lock);
}

void sx_services_stop_run(SxServices *s, const char *name, const char *text)
{
    if (s != NULL)
    {
        stop_tree(s, name, text, 0);
    }
}

int sx_services_ended(SxServices *s, const char *name, const char *text)
{
    if (s == NULL)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    const bool running = v != NULL && v->state == SX_SERVICE_RUNNING;
    if (running)
    {
        v->state = SX_SERVICE_STOPPED;
        v->where[0] = '\0';
        v->ended = true;
        (void)snprintf(v->problem, sizeof v->problem, "%s", (text != NULL) ? text : "");
        show(s, v);
    }
    SDL_UnlockMutex(s->lock);
    return running ? 0 : -1;
}

int sx_services_state(SxServices *s, const char *name, SxServiceState *out)
{
    if (s == NULL || out == NULL)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    if (v != NULL)
    {
        *out = v->state;
    }
    SDL_UnlockMutex(s->lock);
    return (v != NULL) ? 0 : -1;
}

/* ---- list and records ---- */

/* " after=A,B" for a record, "" when it has none. */
static void after_words(const SxServiceRecord *r, char *out, size_t n)
{
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < r->after_count && used < n; i++)
    {
        const int w = snprintf(out + used, n - used, "%s%s", (i == 0) ? " after=" : ",",
                               r->after[i]);
        used = (w > 0) ? used + (size_t)w : used;
    }
}

size_t sx_services_list(SxServices *s, char *text, size_t n)
{
    if (text == NULL || n == 0)
    {
        return 0;
    }
    text[0] = '\0';
    if (s == NULL)
    {
        return 0;
    }
    size_t used = 0;
    SDL_LockMutex(s->lock);
    for (size_t i = 0; i < s->count; i++)
    {
        const Service *v = &s->table[i];
        char after[SX_SERVICE_AFTER_MAX * (SX_SERVICE_NAME_MAX + 1) + 8];
        after_words(&v->record, after, sizeof after);
        const int w = snprintf(text + used, n - used, "%s %s %s%s%s%s%s%s\n", v->record.name,
                               STATE_NAMES[v->state], sx_service_start_word(v->record.start),
                               (v->where[0] != '\0') ? " " : "", v->where, after,
                               (v->problem[0] == '\0') ? ""
                               : v->ended              ? " ended: "
                                                       : " refused: ",
                               v->problem);
        if (w < 0 || (size_t)w >= n - used)
        {
            break;
        }
        used += (size_t)w;
    }
    const size_t count = s->count;
    SDL_UnlockMutex(s->lock);
    return count;
}

int sx_services_record_at(SxServices *s, size_t n, SxServiceRecord *out)
{
    if (s == NULL || out == NULL)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    const bool there = n < s->count;
    if (there)
    {
        *out = s->table[n].record;
    }
    SDL_UnlockMutex(s->lock);
    return there ? 0 : -1;
}

int sx_services_problem(SxServices *s, const char *name, char *out, size_t n)
{
    if (s == NULL || out == NULL || n == 0)
    {
        return -1;
    }
    out[0] = '\0';
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    if (v != NULL)
    {
        (void)snprintf(out, n, "%s", v->problem);
    }
    SDL_UnlockMutex(s->lock);
    return (v != NULL) ? 0 : -1;
}

/* ---- changes ---- */

/* Save a changed record through the store, then put it in the table. */
static int save_change(SxServices *s, const SxServiceRecord *r, char *why, size_t whyn)
{
    SDL_LockMutex(s->lock);
    const SxServiceStore store = s->store;
    const bool has = s->has_store;
    SDL_UnlockMutex(s->lock);
    if (!has)
    {
        (void)snprintf(why, whyn, "service %s: there is no place to keep service records",
                       r->name);
        return -1;
    }
    if (store.save(store.ctx, r, why, whyn) != 0)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    Service *v = find(s, r->name);
    if (v != NULL)
    {
        v->record = *r;
    }
    SDL_UnlockMutex(s->lock);
    (void)snprintf(why, whyn, "service %s: saved", r->name);
    return 0;
}

int sx_services_set_start(SxServices *s, const char *name, const char *user, SxServiceStart start,
                          char *why, size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || !may(user, name, why, whyn))
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    SxServiceRecord r = (v != NULL) ? v->record : (SxServiceRecord){0};
    SDL_UnlockMutex(s->lock);
    if (v == NULL)
    {
        (void)snprintf(why, whyn, "no service %s", (name != NULL) ? name : "");
        return -1;
    }
    r.start = start;
    if (sx_service_record_check(&r, why, whyn) != 0)
    {
        return -1;
    }
    return save_change(s, &r, why, whyn);
}

int sx_services_record(SxServices *s, const char *name, SxServiceRecord *out)
{
    if (s == NULL || out == NULL || name == NULL)
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    const Service *v = find(s, name);
    if (v != NULL)
    {
        *out = v->record;
    }
    SDL_UnlockMutex(s->lock);
    return (v != NULL) ? 0 : -1;
}

/* The record of a service a user may change, copied out; -1 and why when not. */
static int changeable(SxServices *s, const char *name, const char *user, SxServiceRecord *r,
                      char *why, size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || !may(user, name, why, whyn))
    {
        return -1;
    }
    if (sx_services_record(s, name, r) != 0)
    {
        (void)snprintf(why, whyn, "no service %s", (name != NULL) ? name : "");
        return -1;
    }
    return 0;
}

int sx_services_set_param(SxServices *s, const char *name, const char *user, const char *key,
                          const char *value, char *why, size_t whyn)
{
    SxServiceRecord r;
    if (changeable(s, name, user, &r, why, whyn) != 0 ||
        sx_service_param_set(&r, key, value, why, whyn) != 0 ||
        sx_service_record_check(&r, why, whyn) != 0)
    {
        return -1;
    }
    return save_change(s, &r, why, whyn);
}

int sx_services_set_comment(SxServices *s, const char *name, const char *user, const char *comment,
                            char *why, size_t whyn)
{
    SxServiceRecord r;
    if (changeable(s, name, user, &r, why, whyn) != 0)
    {
        return -1;
    }
    if (comment == NULL || !text_ok(comment, SX_SERVICE_COMMENT_MAX))
    {
        (void)snprintf(why, whyn, "service %s: a comment is at most %d printable characters",
                       r.name, SX_SERVICE_COMMENT_MAX);
        return -1;
    }
    (void)snprintf(r.comment, sizeof r.comment, "%s", comment);
    return save_change(s, &r, why, whyn);
}

/* "net, Print" into the record's AFTER: capitals, spaces around a name passed over. */
static int after_parse(const char *text, SxServiceRecord *r, char *why, size_t whyn)
{
    r->after_count = 0;
    const char *p = text;
    while (*p == ' ')
    {
        p++;
    }
    if (*p == '\0')
    {
        return 0;
    }
    for (;;)
    {
        char word[SX_SERVICE_NAME_MAX + 2];
        size_t len = 0;
        while (*p == ' ')
        {
            p++;
        }
        for (; *p != ',' && *p != '\0' && *p != ' '; p++)
        {
            word[(len < sizeof word - 1) ? len : sizeof word - 1] = (char)SDL_toupper(*p);
            len++;
        }
        while (*p == ' ')
        {
            p++;
        }
        word[(len < sizeof word - 1) ? len : sizeof word - 1] = '\0';
        if (len == 0 || len > SX_SERVICE_NAME_MAX || r->after_count >= SX_SERVICE_AFTER_MAX ||
            (*p != ',' && *p != '\0'))
        {
            (void)snprintf(why, whyn, "service %s: depends on: names of 1 to %d of A to Z and 0 "
                           "to 9 with commas between, at most %d", r->name, SX_SERVICE_NAME_MAX,
                           SX_SERVICE_AFTER_MAX);
            return -1;
        }
        (void)snprintf(r->after[r->after_count++], sizeof r->after[0], "%.*s", SX_SERVICE_NAME_MAX, word);
        if (*p == '\0')
        {
            return 0;
        }
        p++;
    }
}

int sx_services_set_after(SxServices *s, const char *name, const char *user, const char *after,
                          char *why, size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || after == NULL || !may(user, name, why, whyn))
    {
        return -1;
    }
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    SxServiceRecord r = (v != NULL) ? v->record : (SxServiceRecord){0};
    int rc = (v != NULL) ? 0 : -1;
    if (v == NULL)
    {
        (void)snprintf(why, whyn, "no service %s", (name != NULL) ? name : "");
    }
    if (rc == 0)
    {
        rc = (after_parse(after, &r, why, whyn) == 0 && after_check(&r, why, whyn) == 0) ? 0 : -1;
    }
    for (size_t i = 0; rc == 0 && i < r.after_count; i++)
    {
        if (find(s, r.after[i]) == NULL)
        {
            (void)snprintf(why, whyn, "service %s: there is no service %s", r.name, r.after[i]);
            rc = -1;
        }
    }
    if (rc == 0)
    {
        /* Tried in the table, then put back: the save decides. */
        const SxServiceRecord old = v->record;
        char ring[PROBLEM_MAX / 2];
        v->record = r;
        if (ring_text(s, (size_t)(v - s->table), ring, sizeof ring))
        {
            (void)snprintf(why, whyn, "service %s: that makes a ring of AFTERs: %s", r.name, ring);
            rc = -1;
        }
        v->record = old;
    }
    SDL_UnlockMutex(s->lock);
    return (rc == 0) ? save_change(s, &r, why, whyn) : -1;
}
