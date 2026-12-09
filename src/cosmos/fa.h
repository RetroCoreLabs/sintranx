/*
 * fa.h - the COSMOS file server (*FA-SERVER) as a sintranx service: ndmonlib's mon_fa_service
 * (src/external/ndmonlib src/cosmos/mon_fa_service.h, its BUGS.md M90) on the one XMSG kernel,
 * run on the kernel thread.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The service (services.h) is FASERV, row "COSMOS file server", record
 * SINTRANX/services/FASERV.json in the root. A service name is an RT name of at most 7 letters
 * and digits (services.h SX_SERVICE_NAME_MAX), so the longer name COSMOS-FILE-SERVER cannot be
 * one; FASERV is sintranx's own choice, not a name from a real SINTRAN.
 *
 * Off by default: a new record says MANUAL, so nothing is named *FA-SERVER until SYSTEM starts
 * the service (the Services tool, or START BOOT in the record). Its settings, both hexadecimal and
 * both required, as nothing is known that would give a default:
 *  - token: the word on the server's replies and first data messages. Measured on real servers:
 *    90BB (D102, four captures) and 9081 (D100, one). How a real server picks it is NOT known
 *    (ndmonlib BUGS.md M90).
 *  - conversation: the first conversation number, counting up by one per conversation. Real
 *    servers' numbers were small (0004, 003F, 0042 to 0046 in the captures).
 * The file root is the SINTRAN root sintranx runs on; files are opened as the user the client
 * reserved (ndmonlib's file layer and USERS.JSON).
 *
 * Threads: the start and the stop are kernel calls; the serving runs on the kernel thread after
 * every call (sx_kernel_add_after): XROUT first (mon_xrout_serve), then the server, again while the
 * XMSG event counter moves. A case the server stops by name stops the whole server; the text goes
 * to the log and to sx_fa_stop_text.
 */
#ifndef SX_FA_H
#define SX_FA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kernel.h"
#include "service_file.h"
#include "services.h"

#define SX_FA_SERVICE "FASERV"
#define SX_FA_PROGRAM "SINTRANX:FASERV"

/**
 * @brief Add the file server to the service manager, stopped; its record is read from
 *        SINTRANX/services/FASERV.json, or made there (MANUAL, no settings) when there is none.
 * @param services The manager.
 * @param files    Where records are kept; NULL: the record is not read or made (MANUAL).
 * @param k        The kernel thread that owns the XMSG kernel.
 * @return 0, or -1 (said why in the log).
 */
int sx_fa_service_add(SxServices *services, SxServiceFiles *files, SxKernel *k);

/**
 * @brief Start the server with these settings (what the service's start does).
 * @param k      The kernel thread.
 * @param token  The "token" setting's text; NULL or "" is refused.
 * @param first  The "conversation" setting's text; NULL or "" is refused.
 * @param where  Gets "*FA-SERVER port XXXX".
 * @param wheren Room in where.
 * @param why    Gets the reason when refused.
 * @param whyn   Room in why.
 * @return 0 serving (*FA-SERVER named), -1 not.
 */
int sx_fa_start(SxKernel *k, const char *token, const char *first, char *where, size_t wheren,
                char *why, size_t whyn);

/**
 * @brief Stop the server: the named port, every session port and every open file closed.
 *        Nothing when it is not running.
 * @param k The kernel thread.
 */
void sx_fa_stop(SxKernel *k);

/**
 * @brief Is the server serving (*FA-SERVER named)?
 * @param k The kernel thread.
 * @return true when serving.
 */
bool sx_fa_serving(SxKernel *k);

/**
 * @brief The text of the case that stopped the server, "" none since the last start.
 * @param k The kernel thread.
 * @param out Gets the text.
 * @param n Room in out.
 */
void sx_fa_stop_text(SxKernel *k, char *out, size_t n);

#endif /* SX_FA_H */
