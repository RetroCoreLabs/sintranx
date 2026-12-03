/*
 * services.h - the service manager: programs and parts sintranx starts at boot or by hand, and
 * SYSTEM stops and starts while sintranx runs.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-rt-services.md sections 1 to 3, the first parts: a service record checked, the
 * start at boot, stop and start by SYSTEM, one row a service in the task list's service group
 * (tasks.h), there also while the service is stopped. The first service is the ssh server
 * (net/ssh_service.c). The manager knows no service by name: each brings its own start, stop and
 * list of connected users.
 *
 * Threads: any thread may call these; one mutex inside guards the table and is never held while
 * a service's own functions run. Stopping is in two steps so that the waiting is done on a thread
 * the caller chooses: sx_services_stop_begin (quick), then sx_services_stop_run (waits).
 */
#ifndef SX_SERVICES_H
#define SX_SERVICES_H

#include <stdbool.h>
#include <stddef.h>

#include "tasks.h"

#define SX_SERVICES_MAX     16
#define SX_SERVICE_NAME_MAX 7 /* an RT name: at most 7 characters, A to Z and 0 to 9 (RTG 2928) */

/* The only user who may stop and start a service (plan-rt-services.md section 1). */
#define SX_SERVICES_ADMIN "SYSTEM"

typedef enum
{
    SX_SERVICE_STOPPED = 0,
    SX_SERVICE_RUNNING,
    SX_SERVICE_STOPPING
} SxServiceState;

/* When it starts: plan-rt-services.md section 2, START (the first two of its values). */
typedef enum
{
    SX_SERVICE_MANUAL = 0, /* by hand only; SINTRAN's LIST-SERVERS start code 0 */
    SX_SERVICE_BOOT        /* at sintranx's start too; start code 1 */
} SxServiceStart;

/* The service record: what is kept about a service when nothing of it runs. */
typedef struct
{
    char name[SX_SERVICE_NAME_MAX + 1];
    char what[SX_TASK_NAME_MAX + 1]; /* its row's name in the task list ("ssh server") */
    SxServiceStart start;
} SxServiceRecord;

/* The service's own work. Never called with the manager's lock held. */
typedef struct
{
    /* Start it. where gets a short text for its row ("127.0.0.1:2222"). 0 started, -1 not and why
     * says the reason. */
    int (*start)(void *ctx, char *where, size_t wheren, char *why, size_t whyn);
    /* Stop it, and wait until it has. text: what connected users are told, with its line ends;
     * NULL: nothing, their lines drop. */
    void (*stop)(void *ctx, const char *text);
    /* The users connected to it, as "USER over ssh" with ", " between; returns how many. NULL:
     * a service nobody connects to. */
    size_t (*users)(void *ctx, char *names, size_t size);
    void *ctx;
} SxServiceOps;

/* Opaque: only services.c sees the fields. */
typedef struct SxServices SxServices;

/**
 * @brief Check a service record.
 * @param r The record.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: no name, a name longer than SX_SERVICE_NAME_MAX or with another character than
 *         A to Z and 0 to 9, no row name, an unknown start.
 */
int sx_service_record_check(const SxServiceRecord *r, char *why, size_t whyn);

/**
 * @brief An empty manager.
 * @param tasks The task list its rows go in; must outlive it. NULL: no rows.
 * @return The manager, or NULL when memory or the mutex could not be had.
 */
SxServices *sx_services_create(SxTasks *tasks);

/**
 * @brief Free a manager. Its services must have been stopped; none is stopped here.
 * @param s The manager; NULL does nothing.
 */
void sx_services_destroy(SxServices *s);

/**
 * @brief Add a service, stopped. Its row shows "stopped".
 * @param s The manager.
 * @param r Its record, checked (sx_service_record_check); copied.
 * @param ops Its work; copied. start and stop are required.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: refused record, a name already there, the table is full, an argument is bad.
 */
int sx_services_add(SxServices *s, const SxServiceRecord *r, const SxServiceOps *ops, char *why,
                    size_t whyn);

/**
 * @brief Start every service whose record says BOOT, in the order added. Those that do not start
 *        stay stopped; each says why in the log.
 * @param s The manager.
 * @return How many were started.
 */
size_t sx_services_boot(SxServices *s);

/**
 * @brief Start a stopped service, as a user.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param why Gets the reason when refused, or "started" and where.
 * @param whyn Room in why.
 * @return 0 started, -1 not.
 */
int sx_services_start(SxServices *s, const char *name, const char *user, char *why, size_t whyn);

/**
 * @brief Who is connected to a service: what SYSTEM sees before a stop.
 * @param s The manager.
 * @param name The service.
 * @param names Gets their names (SxServiceOps.users); "" none.
 * @param size Room in names.
 * @return How many; 0 also for no such service.
 */
size_t sx_services_users(SxServices *s, const char *name, char *names, size_t size);

/**
 * @brief The first step of a stop: a running service is marked stopping. The caller then runs
 *        sx_services_stop_run on a thread that may wait.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: no such service, not running, not allowed.
 */
int sx_services_stop_begin(SxServices *s, const char *name, const char *user, char *why,
                           size_t whyn);

/**
 * @brief The second step: the service's stop, which waits; then it is stopped. Does nothing for a
 *        service that is not stopping.
 * @param s The manager.
 * @param name The service.
 * @param text What its connected users are told (SxServiceOps.stop); NULL nothing.
 */
void sx_services_stop_run(SxServices *s, const char *name, const char *text);

/**
 * @brief A service's state.
 * @param s The manager.
 * @param name The service.
 * @param out Gets it.
 * @return 0, or -1 when there is no such service.
 */
int sx_services_state(SxServices *s, const char *name, SxServiceState *out);

/**
 * @brief The services, one a line: "NAME state start where", e.g. "SSH running boot
 *        127.0.0.1:2222".
 * @param s The manager.
 * @param text Gets the lines; "" none.
 * @param n Room in text.
 * @return How many services.
 */
size_t sx_services_list(SxServices *s, char *text, size_t n);

#endif /* SX_SERVICES_H */
