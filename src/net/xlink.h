/*
 * xlink.h - the XMSG link of sintranx to one other system over TCP (PLAN.md Phase 2).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Wiring only. The bytes on the TCP line are libxmsg's xmsg::tcp (libxmsg src/libxmsg_tcp: the
 * RFC 1662 HDLC byte stream nd100x --hdlc speaks); what crosses the line is ndmonlib's network
 * side of the XMSG kernel (mon_xmsg_net.h). The link is described by the key "link" of
 * SINTRANX/settings/XMSG.json, next to "system_number" (this system's own number, default 900):
 *
 *   "link": { "mode": "listen" or "connect", "address": "127.0.0.1", "port": 1362,
 *             "logical_unit": 752, "remote_number": 901, "remote_name": "B" }
 *
 * "mode": "hub" puts the link on the ND Ethernet link instead (libxmsg xmsg_link_ndeth, the link
 * layer SINTRAN and COSMOS use on Ethernet; ndmonlib mon_xmsg_net_link_add_ndeth): sintranx
 * connects to a hub at address:port (RetroServer's XMSG Ethernet hub, which nd100x's
 * [controller.eth.0] net = tcp:... joins too) and speaks RETH there (libxmsg_tcp/xmsg_reth.h).
 * "remote_number" is the system the connection is opened to. An optional "link_id" (1 to 65535,
 * default SX_XLINK_DEFAULT_LINK_ID) is this side's first link id. START-LINK opens the connection
 * with libxmsg's request, repeated as a SINTRAN K repeats its own: MEASURED on a private hub,
 * 2026-12-19 (libxmsg link/README.md "How a SINTRAN K opens a connection on Ethernet"): the K opens
 * to a known system by itself once "Network server ENNS0 started", eleven requests per burst,
 * bursts 15 s apart and doubling, its link id one up per burst. Its first id differs from boot to
 * boot (04C0, 04C6, 04BF, 03E4) and where it comes from is NOT known; the default here is the id
 * used in the live runs.
 *
 * At the start, as SINTRAN's start-up commands do with XMSG-COMMAND, the other system is named
 * (DEF-REMOTE remote_name remote_number: ndmonlib mon_xrout_define_remote). The side that
 * connects starts the link (START-LINK logical_unit: mon_xrout_start_link, it sends SABM) once
 * the TCP connection is made; the side that listens answers it. Lane 2 measured START-LINK on
 * logical unit 1360B (752).
 *
 * Threads: every use of the TCP line and of ndmonlib is a kernel call (kernel.h), made from a
 * thread of this file's own every SX_XLINK_POLL_MS. A case ndmonlib stops by name, and a line
 * the other side closed, stop the link: the reason is kept (sx_xlink_stop_text) and written to
 * stderr; nothing is worked around here.
 */
#ifndef SX_XLINK_H
#define SX_XLINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kernel.h"

#define SX_XLINK_POLL_MS 20u
/* The first link id of a "hub" link without "link_id" (0x2143, as in libxmsg's live runs). A
 * SINTRAN K's first id differs per boot and its source is NOT known (xlink.h top). */
#define SX_XLINK_DEFAULT_LINK_ID 8515u

typedef enum
{
    SX_XLINK_NONE = 0, /* no "link" key: no link */
    SX_XLINK_LISTEN,
    SX_XLINK_CONNECT,
    SX_XLINK_HUB /* the ND Ethernet link through a hub, RETH over TCP */
} SxXlinkMode;

typedef struct
{
    SxXlinkMode mode;
    char address[64];
    uint16_t port;
    uint16_t logical_unit;
    uint16_t remote_number;
    char remote_name[16];
    uint16_t link_id; /* "hub" only: this side's ND Ethernet link id */
    /* Called on the kernel thread after input from the other system was given to ndmonlib (NULL: none).
     * sintranx wakes TADADM's thread with it (tad/tad.h sx_tad_wake), so the FD's XFSND (XFWTF) returns
     * when the acknowledgement arrives (BUGS.md S63). Not read from the file: the host sets it. */
    void (*on_input)(void *ctx);
    void *on_input_ctx;
} SxXlinkSetting;

/**
 * @brief Read the key "link" of root/SINTRANX/settings/XMSG.json.
 * @return 0 with s->mode SX_XLINK_NONE when there is no file or no key; 0 with the setting; -1
 *         when the key is there and wrong (why says which value).
 */
int sx_xlink_setting_read(const char *root, SxXlinkSetting *s, char *why, size_t why_size);

typedef struct SxXlink SxXlink;

/**
 * @brief Name the other system, open the TCP side and start the poll thread. The SINTRAN core
 *        must be up (sx_core_start).
 * @return The link, or NULL with why (the port could not be opened, ndmonlib refused the name).
 */
SxXlink *sx_xlink_start(SxKernel *k, const SxXlinkSetting *s, char *why, size_t why_size);

/** @brief Stop the thread, close the line, take the network off the kernel. NULL does nothing. */
void sx_xlink_stop(SxXlink *x);

/** @brief Why the link stopped; "" while it runs. */
void sx_xlink_stop_text(SxXlink *x, char *out, size_t n);

/**
 * @brief Is `system` a name in XROUT's table of remote systems (DEF-REMOTE, ndmonlib
 *        mon_xmsg_xrout_net), case not counted? The file client's reach answers -2 for a name that
 *        is not (ndmonlib mon_fa_client.h: LIST-FILES then prints UNKNOWN REMOTE SYSTEM NAME). On
 *        the kernel thread.
 */
bool sx_xlink_remote_known(const char *system);

#endif /* SX_XLINK_H */
