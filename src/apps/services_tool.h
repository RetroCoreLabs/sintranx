/*
 * services_tool.h - "Services", SYSTEM's tool to look after sintranx's services: a native program
 * whose window is made through MON 175B (window-call-design.md), as the text editor's is.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Owner request, 2026-12-03: start, stop, set whether a service starts at boot, and a
 * depends-on list so that a service waits for others. The window: a list (name, state, start
 * mode, depends on), buttons Start, Stop, Restart, the start modes Automatic, Manual, Disabled,
 * a field for depends-on with Set, and a line saying what the last action did or why a service
 * was refused. A stop that ends other services or users' connections asks first, in a system
 * question box (SX_WIN_FLAG_SYSTEM). The window itself wears the system band too, because it
 * changes the whole system (owner, 2026-12-04): its row is marked system
 * (SxNativeProgram.system), and the desktop gives its windows the band (sx_native_is_system,
 * sx_wm_set_system_band). Changes go into the service record (service_file.h) through the
 * service manager's store.
 *
 * The actions are sx_svc_act, which the window calls and the tests drive with no window.
 * Threads: the program's own thread; a stop waits there until the service has stopped.
 */
#ifndef SERVICES_TOOL_H
#define SERVICES_TOOL_H

#include <stdbool.h>
#include <stddef.h>

#include "native_programs.h"
#include "services.h"

#define SX_SVC_ROW_MAX 96 /* one row of the list */
#define SX_SVC_ASK     1  /* sx_svc_act: ask first */

/** What a button asks for. */
typedef enum
{
    SX_SVC_START = 0,
    SX_SVC_STOP,
    SX_SVC_RESTART,
    SX_SVC_AUTOMATIC, /* START=BOOT */
    SX_SVC_MANUAL,    /* START=MANUAL */
    SX_SVC_DISABLED,  /* START=DISABLED */
    SX_SVC_DEPENDS,   /* AFTER = the value */
    SX_SVC_SETTINGS,  /* parameters: "name=value" pairs with spaces between; "name=" takes one away */
    SX_SVC_COMMENT    /* the comment = the value */
} SxSvcAction;

/** What the tool works on; given to sx_native_add as the program's host. */
typedef struct
{
    SxServices *services;
    /* Stop a service now and wait until it has stopped, as user: sx_services_stop_begin, what the
     * service's users need (the ssh server's log them out), sx_services_stop_run. 0, or -1 and
     * why. NULL: begin and run with no text for the users. */
    int (*stop)(void *ctx, const char *name, const char *user, char *why, size_t whyn);
    void *ctx;
} SxSvcHost;

/**
 * @brief Carry out a button's action.
 * @param h The host.
 * @param user Who asks; the manager refuses all but SYSTEM.
 * @param a The action.
 * @param name The service.
 * @param value SX_SVC_DEPENDS: the names with commas between; else not used.
 * @param asked The question for a stop was answered Stop.
 * @param why Gets what was done, the question to ask (SX_SVC_ASK), or why refused.
 * @param whyn Room in why.
 * @return 0 done; SX_SVC_ASK: a stop or restart would end the services or connections that why
 *         names, ask and call again with asked true; -1 refused.
 */
int sx_svc_act(const SxSvcHost *h, const char *user, SxSvcAction a, const char *name,
               const char *value, bool asked, char *why, size_t whyn);

/**
 * @brief The list's rows: name, state, start mode (Automatic, Manual, Disabled), depends on
 *        ("-" none), in the order the services were added.
 * @param s The manager.
 * @param rows Gets the rows.
 * @param max Room in rows.
 * @return How many rows.
 */
size_t sx_svc_rows(SxServices *s, char rows[][SX_SVC_ROW_MAX], size_t max);

/**
 * @brief A record's parameters as the Settings field shows them: "port=22 address=127.0.0.1";
 *        "" none.
 * @param r The record.
 * @param out Gets the text.
 * @param n Room in out.
 */
void sx_svc_settings_text(const SxServiceRecord *r, char *out, size_t n);

/**
 * @brief What the window's note says about a service: "FAILED: why" when its last start failed,
 *        then its settings and its comment.
 * @param s The manager.
 * @param name The service.
 * @param out Gets the text; "" no such service.
 * @param n Room in out.
 */
void sx_svc_detail(SxServices *s, const char *name, char *out, size_t n);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Services"; the host
 *        given to sx_native_add is an SxSvcHost that outlives it.
 */
const SxNativeProgram *sx_services_tool_program(void);

#endif /* SERVICES_TOOL_H */
