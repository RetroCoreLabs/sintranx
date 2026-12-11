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

/* When it starts: plan-rt-services.md section 2, START (three of its values). */
typedef enum
{
    SX_SERVICE_MANUAL = 0, /* by hand only; SINTRAN's LIST-SERVERS start code 0 */
    SX_SERVICE_BOOT,       /* at sintranx's start too; start code 1 */
    SX_SERVICE_DISABLED    /* never: a start is refused by name */
} SxServiceStart;

#define SX_SERVICE_PROGRAM_MAX 40 /* "SINTRANX:SSH", "(SYSTEM)X:PROG" */
#define SX_SERVICE_AFTER_MAX   8  /* services one service may depend on */

/* Settings (owner, 2026-12-04): named parameters a service reads when it starts (the ssh server's
 * port and address), and a free comment for the people who run it. */
#define SX_SERVICE_PARAMS_MAX      8
#define SX_SERVICE_PARAM_NAME_MAX  15  /* a to z, 0 to 9, - and _; kept in small letters */
#define SX_SERVICE_PARAM_VALUE_MAX 63  /* printable text, no line end */
#define SX_SERVICE_COMMENT_MAX     200 /* printable text, no line end */

typedef struct
{
    char name[SX_SERVICE_PARAM_NAME_MAX + 1];
    char value[SX_SERVICE_PARAM_VALUE_MAX + 1];
} SxServiceParam;

/* The service record: what is kept about a service when nothing of it runs. The file form of
 * it is service_file.h. */
typedef struct
{
    char name[SX_SERVICE_NAME_MAX + 1];
    char what[SX_TASK_NAME_MAX + 1]; /* its row's name in the task list ("ssh server") */
    SxServiceStart start;
    char program[SX_SERVICE_PROGRAM_MAX + 1]; /* what it runs; "" not given */
    /* AFTER: the services that must be running before this one starts (plan section 2). */
    char after[SX_SERVICE_AFTER_MAX][SX_SERVICE_NAME_MAX + 1];
    size_t after_count;
    SxServiceParam params[SX_SERVICE_PARAMS_MAX]; /* in the order set */
    size_t param_count;
    char comment[SX_SERVICE_COMMENT_MAX + 1]; /* "" none */
} SxServiceRecord;

/* Where a changed record is kept (service_file.h in the program, a fake in the tests). save
 * returns 0, or -1 and why; then the change is not made. */
typedef struct
{
    int (*save)(void *ctx, const SxServiceRecord *r, char *why, size_t whyn);
    void *ctx;
} SxServiceStore;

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
 *         A to Z and 0 to 9, no row name, an unknown start, an AFTER name that is not a service
 *         name, is the service itself or is there twice, more than SX_SERVICE_AFTER_MAX of them.
 */
int sx_service_record_check(const SxServiceRecord *r, char *why, size_t whyn);

/**
 * @brief A parameter's value.
 * @param r The record.
 * @param name Its name, in any case.
 * @return The value, or NULL when the record has no such parameter.
 */
const char *sx_service_param(const SxServiceRecord *r, const char *name);

/**
 * @brief Set a parameter in a record (not saved): the name is kept in small letters; an empty
 *        value takes the parameter away.
 * @param r The record.
 * @param name 1 to SX_SERVICE_PARAM_NAME_MAX of a to z, 0 to 9, - and _ (capitals are taken as
 *             small letters).
 * @param value Printable text of at most SX_SERVICE_PARAM_VALUE_MAX characters; "" takes it away.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: a bad name or value, SX_SERVICE_PARAMS_MAX parameters already.
 */
int sx_service_param_set(SxServiceRecord *r, const char *name, const char *value, char *why,
                         size_t whyn);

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
 * @brief Where changed records are saved. Without one sx_services_set_start and
 *        sx_services_set_after are refused.
 * @param s The manager.
 * @param store Copied; NULL takes it away.
 */
void sx_services_set_store(SxServices *s, const SxServiceStore *store);

/**
 * @brief Start every service whose record says BOOT (or marked by sx_services_boot_once), by name.
 *        A service's AFTER services are started first, and it starts only when they run. Refused
 *        by name, in the log and in the list (sx_services_list, sx_services_problem): a service in
 *        a ring of AFTERs (the ring written out), an AFTER that is not there or is DISABLED, an
 *        AFTER that did not start. Those that do not start stay stopped.
 * @param s The manager.
 * @return How many were started, AFTER services started for another included.
 */
size_t sx_services_boot(SxServices *s);

/**
 * @brief Start the service at this boot as if its record said BOOT; the record is not changed
 *        (--start-service=NAME, and --ssh for SSH). Its AFTER services are started first, as at
 *        any boot. A service whose record says DISABLED never starts, also not this way.
 * @param s The manager.
 * @param name The service.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0 marked, -1 refused: no such service, DISABLED, in a ring of AFTERs, an AFTER that is
 *         not there or is DISABLED.
 */
int sx_services_boot_once(SxServices *s, const char *name, char *why, size_t whyn);

/**
 * @brief The services the command line asks to start at this boot: each --start-service=NAME
 *        (it may be given again and again), and SSH for --ssh, which is a shorthand for
 *        --start-service=SSH (--ssh-port and --ssh-address start the ssh server too, as they
 *        always have). Small letters are taken as capitals; a name given twice is kept once.
 *        Whether the names are services is not looked at here (sx_services_boot_once does).
 * @param argc As main's.
 * @param argv As main's.
 * @param names Gets the names.
 * @param max Room in names.
 * @param count Gets how many.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: an empty name, a name longer than SX_SERVICE_NAME_MAX or with another
 *         character than A to Z and 0 to 9, --start-service without "=NAME", more than max names.
 */
int sx_services_options(int argc, char *const argv[], char names[][SX_SERVICE_NAME_MAX + 1],
                        size_t max, size_t *count, char *why, size_t whyn);

/**
 * @brief The lines --help prints for these options, each ended with a line end.
 * @return The text.
 */
const char *sx_services_options_help(void);

/**
 * @brief Start a stopped service, as a user. Its AFTER services that are stopped are started
 *        first; a DISABLED service, a ring, or an AFTER missing, DISABLED or not starting is
 *        refused by name.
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
 * @brief The running services that depend on a service, also through others: those a stop of it
 *        stops first. What SYSTEM is asked about before the stop.
 * @param s The manager.
 * @param name The service.
 * @param names Gets their names with ", " between; "" none.
 * @param size Room in names.
 * @return How many.
 */
size_t sx_services_dependants(SxServices *s, const char *name, char *names, size_t size);

/**
 * @brief The first step of a stop: a running service is marked stopping, and with it every
 *        running service that depends on it (sx_services_dependants). The caller then runs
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
 * @brief The second step: the services that depend on it and are stopping are stopped first,
 *        then the service itself; each stop waits. Does nothing for a service that is not
 *        stopping.
 * @param s The manager.
 * @param name The service.
 * @param text What its connected users are told (SxServiceOps.stop); NULL nothing.
 */
void sx_services_stop_run(SxServices *s, const char *name, const char *text);

/**
 * @brief A running service ended by itself (BUGS S64: the COSMOS file server stopping a case by
 *        name): it is stopped, its row says "stopped", and text is kept as its problem
 *        (sx_services_problem; the list writes " ended: text"). Its stop function is NOT called:
 *        it has stopped already. Services that depend on it are not touched. Nothing for a
 *        service that is not running (a stop asked for is under way, or it never started).
 *        May be called from any thread, but not from inside the service's own start or stop.
 * @param s The manager.
 * @param name The service.
 * @param text Why it ended; NULL is kept as "".
 * @return 0 marked, -1 no such service or not running.
 */
int sx_services_ended(SxServices *s, const char *name, const char *text);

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
 *        127.0.0.1:2222"; start is boot, manual or disabled; then " after=A,B" when it depends on
 *        others, and " refused: why" when its last start was refused (sx_services_problem).
 * @param s The manager.
 * @param text Gets the lines; "" none.
 * @param n Room in text.
 * @return How many services.
 */
size_t sx_services_list(SxServices *s, char *text, size_t n);

/**
 * @brief The n-th service's record (in the order added).
 * @param s The manager.
 * @param n Its place.
 * @param out Gets the record.
 * @return 0, or -1 past the end.
 */
int sx_services_record_at(SxServices *s, size_t n, SxServiceRecord *out);

/**
 * @brief Why the service's last start was refused (a ring, an AFTER missing or not starting, its
 *        own start's reason); cleared when it starts.
 * @param s The manager.
 * @param name The service.
 * @param out Gets the text; "" none.
 * @param n Room in out.
 * @return 0, or -1 when there is no such service.
 */
int sx_services_problem(SxServices *s, const char *name, char *out, size_t n);

/**
 * @brief Change when a service starts, as a user, and save the record (sx_services_set_store).
 *        A running service goes on running.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param start The new start.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: not allowed, no such service, a bad start, no store, the save failed (the
 *         record is then as it was).
 */
int sx_services_set_start(SxServices *s, const char *name, const char *user, SxServiceStart start,
                          char *why, size_t whyn);

/**
 * @brief Change what a service depends on, as a user, and save the record.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param after Names with commas between ("NET,PRINT"); "" none. Spaces around a name are
 *              passed over; small letters are taken as capitals.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: not allowed, no such service, a bad name, a name that is no service, a ring
 *         (written out in why), no store, the save failed (the record is then as it was).
 */
int sx_services_set_after(SxServices *s, const char *name, const char *user, const char *after,
                          char *why, size_t whyn);

/**
 * @brief Set one of a service's parameters, as a user, and save the record. A running service
 *        uses the new value at its next start.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param key The parameter (sx_service_param_set).
 * @param value Its value; "" takes it away.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1: not allowed, no such service, a bad name or value, no store, the save failed
 *         (the record is then as it was).
 */
int sx_services_set_param(SxServices *s, const char *name, const char *user, const char *key,
                          const char *value, char *why, size_t whyn);

/**
 * @brief Set a service's comment, as a user, and save the record.
 * @param s The manager.
 * @param name The service.
 * @param user Who asks; only SX_SERVICES_ADMIN may.
 * @param comment Printable text of at most SX_SERVICE_COMMENT_MAX characters; "" none.
 * @param why Gets the reason when refused.
 * @param whyn Room in why.
 * @return 0, or -1 as sx_services_set_param.
 */
int sx_services_set_comment(SxServices *s, const char *name, const char *user, const char *comment,
                            char *why, size_t whyn);

/**
 * @brief A service's record, by name.
 * @param s The manager.
 * @param name The service.
 * @param out Gets the record.
 * @return 0, or -1 when there is no such service.
 */
int sx_services_record(SxServices *s, const char *name, SxServiceRecord *out);

/**
 * @brief A start word as the list and the record file write it: "boot", "manual", "disabled".
 * @param start The start.
 * @return The word; "?" for an unknown start.
 */
const char *sx_service_start_word(SxServiceStart start);

#endif /* SX_SERVICES_H */
