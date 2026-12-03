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

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#define WHERE_MAX 24

typedef struct
{
    SxServiceRecord record;
    SxServiceOps ops;
    SxServiceState state;
    char where[WHERE_MAX];
    int task_id; /* its row in the task list; -1 none */
} Service;

struct SxServices
{
    SDL_Mutex *lock;
    SxTasks *tasks;
    Service table[SX_SERVICES_MAX];
    size_t count;
};

static const char *const STATE_NAMES[] = {"stopped", "running", "stopping"};

int sx_service_record_check(const SxServiceRecord *r, char *why, size_t whyn)
{
    if (r == NULL || why == NULL || whyn == 0)
    {
        return -1;
    }
    const size_t n = strnlen(r->name, sizeof r->name);
    if (n == 0 || n > SX_SERVICE_NAME_MAX)
    {
        (void)snprintf(why, whyn, "a service's name has 1 to %d characters",
                       SX_SERVICE_NAME_MAX);
        return -1;
    }
    for (size_t i = 0; i < n; i++)
    {
        const char c = r->name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
        {
            (void)snprintf(why, whyn, "service %s: a name has only A to Z and 0 to 9", r->name);
            return -1;
        }
    }
    if (r->what[0] == '\0')
    {
        (void)snprintf(why, whyn, "service %s: no name for its row in the task list", r->name);
        return -1;
    }
    if (r->start != SX_SERVICE_MANUAL && r->start != SX_SERVICE_BOOT)
    {
        (void)snprintf(why, whyn, "service %s: an unknown start", r->name);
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
    (void)snprintf(why, whyn, "only %s may stop and start service %s", SX_SERVICES_ADMIN,
                   (name != NULL) ? name : "");
    return false;
}

/* Start one, the right to do so already checked. */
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
    const int rc = ops.start(ops.ctx, where, sizeof where, why, whyn);
    SDL_LockMutex(s->lock);
    v->state = (rc == 0) ? SX_SERVICE_RUNNING : SX_SERVICE_STOPPED;
    (void)snprintf(v->where, sizeof v->where, "%s", (rc == 0) ? where : "");
    show(s, v);
    SDL_UnlockMutex(s->lock);
    if (rc == 0)
    {
        (void)snprintf(why, whyn, "started %s", where);
    }
    return rc;
}

size_t sx_services_boot(SxServices *s)
{
    if (s == NULL)
    {
        return 0;
    }
    size_t started = 0;
    SDL_LockMutex(s->lock);
    const size_t count = s->count;
    SDL_UnlockMutex(s->lock);
    for (size_t i = 0; i < count; i++)
    {
        SDL_LockMutex(s->lock);
        const SxServiceRecord r = s->table[i].record;
        SDL_UnlockMutex(s->lock);
        char why[256] = "";
        if (r.start != SX_SERVICE_BOOT)
        {
            continue;
        }
        if (start_one(s, r.name, why, sizeof why) == 0)
        {
            started++;
        }
        else
        {
            SDL_Log("service %s: not started: %s", r.name, why);
        }
    }
    return started;
}

int sx_services_start(SxServices *s, const char *name, const char *user, char *why, size_t whyn)
{
    if (s == NULL || why == NULL || whyn == 0 || !may(user, name, why, whyn))
    {
        return -1;
    }
    return start_one(s, name, why, whyn);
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
        v->state = SX_SERVICE_STOPPING;
        show(s, v);
        rc = 0;
    }
    SDL_UnlockMutex(s->lock);
    return rc;
}

void sx_services_stop_run(SxServices *s, const char *name, const char *text)
{
    if (s == NULL)
    {
        return;
    }
    SDL_LockMutex(s->lock);
    Service *v = find(s, name);
    const bool stopping = v != NULL && v->state == SX_SERVICE_STOPPING;
    const SxServiceOps ops = stopping ? v->ops : (SxServiceOps){0};
    SDL_UnlockMutex(s->lock);
    if (!stopping)
    {
        return;
    }
    ops.stop(ops.ctx, text);
    SDL_LockMutex(s->lock);
    v->state = SX_SERVICE_STOPPED;
    v->where[0] = '\0';
    show(s, v);
    SDL_UnlockMutex(s->lock);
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
        const int w = snprintf(text + used, n - used, "%s %s %s%s%s\n", v->record.name,
                               STATE_NAMES[v->state],
                               (v->record.start == SX_SERVICE_BOOT) ? "boot" : "manual",
                               (v->where[0] != '\0') ? " " : "", v->where);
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
