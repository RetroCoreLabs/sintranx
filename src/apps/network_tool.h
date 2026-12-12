/*
 * network_tool.h - "Network", the Control Panel's window on this system's XMSG network (PLAN J2):
 * a native program whose window is made through MON 175B (window-call-design.md), as the
 * Terminals tool's is (terminals_tool.h). Read only: it shows, it changes nothing.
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
 *  - the remote systems and the routes XROUT knows (mon_xmsg_xrout_net: DEF-REMOTE, the routes).
 * The ndmonlib records are read on the kernel thread.
 *
 * Threads: the program's own thread for the window; the records are read on the kernel thread.
 */
#ifndef NETWORK_TOOL_H
#define NETWORK_TOOL_H

#include <stddef.h>

#include "native_programs.h"
#include "run.h"

#define SX_NETWORK_ROW_MAX 100 /* one line */

/** @brief What the tool is given: the runner, and the host's own words on the link. */
typedef struct
{
    SxRunner *runner;
    /* The link lines (net/xlink.h): one line a fact, '\n' between; NULL: "no link code in this
     * build". Called on the tool's thread or the MCP thread. */
    void (*link_text)(void *ctx, char *out, size_t n);
    void *ctx;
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

/**
 * @brief The tool as a row of the native subsystem, started by its name "Network"; the host
 *        given to sx_native_add is an SxNetworkHost kept by the caller.
 */
const SxNativeProgram *sx_network_tool_program(void);

#endif /* NETWORK_TOOL_H */
