/*
 * network_tool.h - "Network", the Control Panel's window on this system's XMSG network (PLAN J2):
 * a native program whose window is made through MON 175B (window-call-design.md), as the
 * Terminals tool's is (terminals_tool.h). It shows the XMSG state as it is now; SYSTEM can add
 * remote systems and routes, which go into the start-up job and take effect at the next start
 * (sx_network_startup_add). It never changes ndmonlib's XMSG records while sintranx runs.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The lines, each read where the system keeps it:
 *  - the XMSG system number and name: ndmonlib MonSystem.xmsg_system_number and
 *    .xmsg_system_name, which core.c set from SINTRANX/settings/XMSG.json ("system_number",
 *    default 900; "system_name", none by default);
 *  - whether XMSG runs (MonSystem.xmsg) and how often it was started (.xmsg_starts);
 *  - the link: what the host says (SxNetworkHost.link_text: the key "link" of the same file and
 *    whether the link runs; net/xlink.h), as the tool itself has no link code;
 *  - the remote systems and the routes XROUT knows (mon_xmsg_xrout_net: DEF-REMOTE, the routes);
 *  - whether the COSMOS file server runs: the service fa_service (SX_FA_SERVICE) of the service
 *    manager, the same record the Services window shows. SYSTEM starts and stops it from here
 *    through sx_svc_act, as the Services window's Start and Stop do (PLAN J2).
 * The ndmonlib records are read on the kernel thread.
 *
 * Threads: the program's own thread for the window; the records are read on the kernel thread.
 */
#ifndef NETWORK_TOOL_H
#define NETWORK_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"
#include "services_tool.h"

#define SX_NETWORK_ROW_MAX 100 /* one line */

/** @brief What the tool is given: the runner, and the host's own words on the link. */
typedef struct
{
    SxRunner *runner;
    /* The link lines (net/xlink.h): one line a fact, '\n' between; NULL: "no link code in this
     * build". Called on the tool's thread or the MCP thread. */
    void (*link_text)(void *ctx, char *out, size_t n);
    void *ctx;
    /* The service manager, for the COSMOS file server's line and its Start and Stop buttons;
     * NULL: the line says there is no service manager and there are no buttons. */
    const SxSvcHost *svc;
    /* The file server's service name, SX_FA_SERVICE of cosmos/fa.h; NULL as svc NULL. */
    const char *fa_service;
} SxNetworkHost;

/**
 * @brief The window's lines.
 * @param h The host.
 * @param rows Gets the lines.
 * @param max Room in rows.
 * @return How many lines; 0 when h or its runner is NULL or the kernel did not run the read.
 */
size_t sx_network_rows(const SxNetworkHost *h, char rows[][SX_NETWORK_ROW_MAX], size_t max);

/**
 * @brief The lines as one text, a line each, for the MCP tool `network`.
 * @return 0, or -1 with out saying why.
 */
int sx_network_text(const SxNetworkHost *h, char *out, size_t n);

/* The start-up job the window writes into, under the root (guide 05-administration.md, "Batch jobs
 * and the start-up job"): the mode file with XMSG-COMMAND's lines, the batch job that runs it, the
 * file the job's output goes to, and the initial command that runs the job at boot. */
#define SX_NETWORK_STARTUP_MODE   "SYSTEM/XMSG-STARTEX.MODE"
#define SX_NETWORK_STARTUP_BATC   "SYSTEM/XMSG-STARTEX.BATC"
#define SX_NETWORK_STARTUP_OUTPUT "SYSTEM/SYSTEM-OUTPUT-1.SYMB"
#define SX_NETWORK_STARTUP_APPEND "APPEND-BATCH 1 (SYSTEM)XMSG-STARTEX:BATC SYSTEM-OUTPUT-1"

/**
 * @brief Add one XMSG-COMMAND line to the start-up job, to be carried out at the next start.
 *
 * The mode file SX_NETWORK_STARTUP_MODE is made when missing as
 *     @XMSG-COMMAND / DEFINE-LOCAL-SYSTEM,<system_number> / EXIT
 * (CR LF line ends, the form XMSG-SYSTEMS:SNX saves and @MODE runs), and the line goes in before
 * its EXIT. The batch job SX_NETWORK_STARTUP_BATC (@ENTER SYSTEM,,, / @MODE
 * (SYSTEM)XMSG-STARTEX:MODE,, / ESC ESC, CR line ends as ndmonlib's batch tests write them) and an
 * empty output file are made when missing. The initial commands SET-ERROR-DEVICE 1, BATCH and
 * SX_NETWORK_STARTUP_APPEND are added at the end of SINTRANX/initial-commands.txt, each only when
 * no line of the file is already that command.
 *
 * Nothing is carried out now: XMSG-COMMAND checks the line when the job runs at the next start,
 * and what it answers is in (SYSTEM)SYSTEM-OUTPUT-1:SYMB.
 *
 * @param root          The SINTRAN root.
 * @param system_number This system's XMSG number, for DEFINE-LOCAL-SYSTEM in a new mode file.
 * @param line          The XMSG-COMMAND line, e.g. "DEFINE-REMOTE-NAME,,LANE2,100".
 * @param why           Gets what was done, or why nothing was.
 * @param whyn          Room in why.
 * @return 0 when the line was added, 1 when the mode file had it already, -1 when nothing was
 *         written (a mode file with no EXIT line, a file that could not be read or written).
 */
int sx_network_startup_add(const char *root, unsigned system_number, const char *line, char *why,
                           size_t whyn);

/**
 * @brief Take lines back out of the start-up job's mode file, to take effect at the next start.
 *
 * Every line of SX_NETWORK_STARTUP_MODE that begins with start is taken out, e.g. start
 * "DEFINE-REMOTE-NAME,,LANE2," takes out the system LANE2 whatever its number, and
 * "DEFINE-SYSTEM-ROUTE,,LANEB," the route to LANEB. The other lines, the batch job and the initial
 * commands stay as they are: a job with no DEFINE- line left only defines the local system.
 * Nothing is carried out now.
 *
 * @param root  The SINTRAN root.
 * @param start The beginning of the lines to take out; it must begin with "DEFINE-" and end with
 *              ",", so @XMSG-COMMAND, DEFINE-LOCAL-SYSTEM's line and EXIT cannot be named.
 * @param why   Gets what was done, or why nothing was.
 * @param whyn  Room in why.
 * @return 0 when lines were taken out, 1 when the job has no such line (or no mode file), -1 when
 *         nothing was written (a bad start, a file that could not be read or written).
 */
int sx_network_startup_remove(const char *root, const char *start, char *why, size_t whyn);

/**
 * @brief The tool as a row of the native subsystem, started by its name "Network"; the host
 *        given to sx_native_add is an SxNetworkHost kept by the caller.
 */
const SxNativeProgram *sx_network_tool_program(void);

#endif /* NETWORK_TOOL_H */
