/*
 * xlink.c - the XMSG link of sintranx to one other system over TCP (see xlink.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "xlink.h"

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "cJSON.h"
#include "libxmsg_tcp/xmsg_reth.h"
#include "libxmsg_tcp/xmsg_tcp.h"
#include "mon_xmsg.h"
#include "mon_xmsg_net.h"
#ifdef SX_HAVE_FA_CLIENT
#include "mon_fa_client.h"
#endif

#define XLINK_SETTING_FILE "SINTRANX/settings/XMSG.json"
/* A connect refused (the other side not listening yet) is tried again after this time. */
#define XLINK_REDIAL_MS 500u

struct SxXlink
{
    SxKernel *k;
    SxXlinkSetting set;
    XmsgTcp tcp;
    XmsgTransportPort port; /* xmsg_tcp_port(&tcp) */
    XmsgReth reth;          /* "hub": the RETH stream on tcp (xmsg_reth.h) */
    uint32_t frame_now_ms;  /* "hub": the time of this step, for on_hub_frame */
    int frame_status;       /* "hub": 1, or the first mon_xmsg_net_input_frame failure this step */
    const char *frame_why;
    bool frame_got;
    MonXmsgNet *net;
    uint64_t next_dial_ms;
    bool started;           /* START-LINK done (after the connect, or after the accept) */
    bool had_peer;          /* a TCP peer was connected once */
    bool lost;              /* the TCP line was lost after the link started and is not back yet */
    SDL_AtomicInt quit;
    SDL_Mutex *lock;        /* stop text */
    char stop[320];
    SDL_Thread *thread;
};

/* ---- the setting ---- */

static int read_small_file(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
    {
        return -1;
    }
    const size_t got = fread(buf, 1, n - 1, f);
    const int bad = ferror(f) || !feof(f);
    (void)fclose(f);
    if (bad)
    {
        return -1;
    }
    buf[got] = '\0';
    return 0;
}

/* A whole number lo..hi under key in o; -1 when missing or out of range. */
static long number_of(const cJSON *o, const char *key, long lo, long hi)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(v) || v->valuedouble != (double)(long)v->valuedouble)
    {
        return -1;
    }
    const long n = (long)v->valuedouble;
    return (n >= lo && n <= hi) ? n : -1;
}

/* A text of 1..max printable characters without a space under key in o, copied to out. */
static bool text_of(const cJSON *o, const char *key, size_t max, char *out, size_t n)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    const char *s = cJSON_IsString(v) ? v->valuestring : NULL;
    const size_t len = (s != NULL) ? strlen(s) : 0;
    if (len == 0 || len > max || len >= n)
    {
        return false;
    }
    for (size_t i = 0; i < len; i++)
    {
        const unsigned char c = (unsigned char)s[i];
        if (c <= ' ' || c >= 0x7Fu)
        {
            return false;
        }
    }
    (void)snprintf(out, n, "%s", s);
    return true;
}

int sx_xlink_setting_read(const char *root, SxXlinkSetting *s, char *why, size_t why_size)
{
    memset(s, 0, sizeof *s);
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/" XLINK_SETTING_FILE, (root != NULL) ? root : ".") >=
        (int)sizeof path)
    {
        return 0;
    }
    char text[4096];
    if (read_small_file(path, text, sizeof text) != 0)
    {
        return 0;
    }
    cJSON *j = cJSON_Parse(text);
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(j, "link");
    if (o == NULL)
    {
        cJSON_Delete(j);
        return 0;
    }
    const char *bad = NULL;
    const cJSON *mode = cJSON_GetObjectItemCaseSensitive(o, "mode");
    const char *m = cJSON_IsString(mode) ? mode->valuestring : "";
    const long port = number_of(o, "port", 1, 65535);
    const long lu = number_of(o, "logical_unit", 1, 65535);
    const long remote = number_of(o, "remote_number", 1, 65535);
    long link_id = SX_XLINK_DEFAULT_LINK_ID;
    if (strcmp(m, "listen") == 0)
    {
        s->mode = SX_XLINK_LISTEN;
    }
    else if (strcmp(m, "connect") == 0)
    {
        s->mode = SX_XLINK_CONNECT;
    }
    else if (strcmp(m, "hub") == 0)
    {
        s->mode = SX_XLINK_HUB;
        if (cJSON_GetObjectItemCaseSensitive(o, "link_id") != NULL)
        {
            /* 0 is no link id (libxmsg xmsg_node_init_ndeth refuses it). */
            link_id = number_of(o, "link_id", 1, 65535);
            if (link_id < 0)
            {
                bad = "\"link_id\" is not a whole number 1 to 65535";
            }
        }
    }
    else
    {
        bad = "\"mode\" is not \"listen\", \"connect\" or \"hub\"";
    }
    if (bad == NULL && !text_of(o, "address", sizeof s->address - 1, s->address, sizeof s->address))
    {
        bad = "\"address\" is not a name or IPv4 address";
    }
    else if (bad == NULL && port < 0)
    {
        bad = "\"port\" is not a whole number 1 to 65535";
    }
    else if (bad == NULL && lu < 0)
    {
        bad = "\"logical_unit\" is not a whole number 1 to 65535";
    }
    else if (bad == NULL && remote < 0)
    {
        bad = "\"remote_number\" is not a whole number 1 to 65535";
    }
    else if (bad == NULL &&
             !text_of(o, "remote_name", sizeof s->remote_name - 1, s->remote_name, sizeof s->remote_name))
    {
        bad = "\"remote_name\" is not 1 to 15 printable characters without a space";
    }
    cJSON_Delete(j);
    if (bad != NULL)
    {
        (void)snprintf(why, why_size, "%s: \"link\": %s", path, bad);
        memset(s, 0, sizeof *s);
        return -1;
    }
    s->port = (uint16_t)port;
    s->logical_unit = (uint16_t)lu;
    s->remote_number = (uint16_t)remote;
    s->link_id = (s->mode == SX_XLINK_HUB) ? (uint16_t)link_id : 0u;
    return 0;
}

/* ---- the line, on the kernel thread ---- */

static int link_write(void *ctx, const uint8_t *bytes, size_t len)
{
    SxXlink *x = ctx;
    return x->port.write(x->port.ctx, bytes, len);
}

/* "hub": one whole Ethernet frame out, as one RETH record (sent on the next xmsg_reth_poll). */
static int hub_send_frame(void *ctx, const uint8_t *frame, size_t len)
{
    SxXlink *x = ctx;
    return xmsg_reth_send(&x->reth, frame, len);
}

/* "hub": one whole Ethernet frame in, from xmsg_reth_poll. */
static void on_hub_frame(void *ctx, const uint8_t *frame, size_t len)
{
    SxXlink *x = ctx;
    const char *why = "";
    const int r =
        mon_xmsg_net_input_frame(x->net, x->set.logical_unit, frame, len, x->frame_now_ms, &why);
    if (r != 1 && x->frame_status == 1)
    {
        x->frame_status = r;
        x->frame_why = why;
    }
    x->frame_got = true;
}

static void stop_with(SxXlink *x, const char *text)
{
    SDL_LockMutex(x->lock);
    if (x->stop[0] == '\0')
    {
        (void)snprintf(x->stop, sizeof x->stop, "%s", text);
        (void)fprintf(stderr, "sintranx: XMSG link stopped: %s\n", text);
    }
    SDL_UnlockMutex(x->lock);
    SDL_SetAtomicInt(&x->quit, 1);
}

bool sx_xlink_remote_known(const char *system)
{
    MonXmsg *k = mon_xmsg_system();
    const MonXroutNet *n = (k != NULL) ? mon_xmsg_xrout_net(k) : NULL;
    const size_t len = (system != NULL) ? strlen(system) : 0u;
    if (n == NULL || len == 0u)
    {
        return false;
    }
    for (size_t i = 0; i < MON_XROUT_REMOTES; i++)
    {
        const MonXroutRemote *r = &n->remotes[i];
        if (r->used && r->len == len && SDL_strncasecmp((const char *)r->name, system, len) == 0)
        {
            return true;
        }
    }
    return false;
}

#ifdef SX_HAVE_FA_CLIENT
/* The COSMOS file-access client (ndmonlib mon_fa_client.h): LIST-FILES and COPY-FILE with a name on
 * the other system. The command is a job: it starts on the kernel thread and returns at once, the
 * kernel steps it after every call (fa_after), the link's own thread ticks the node that carries the
 * conversation (poll_call), and the terminal that typed the command waits on its own thread
 * (sx_kernel_wait_news, woken by fa_wake). Nothing here waits: before, the command ran this link's
 * poll in a loop on the kernel thread until the other system answered, and every other terminal's
 * and program's calls waited (ndmonlib BUGS.md M119). */
static int fa_reach(void *ctx, const char *system, XmsgNode **node, uint16_t *peer_node,
                    uint16_t *peer_system)
{
    SxXlink *x = ctx;
    if (!sx_xlink_remote_known(system))
    {
        return -2; /* no such name in XROUT's table: LIST-FILES prints UNKNOWN REMOTE SYSTEM NAME */
    }
    if (x->net == NULL || SDL_GetAtomicInt(&x->quit) != 0 ||
        SDL_strcasecmp(system, x->set.remote_name) != 0)
    {
        return -1;
    }
    /* mon_xmsg_net numbers a link's peer node with the system number (link_to). */
    *peer_node = x->set.remote_number;
    *peer_system = x->set.remote_number;
    /* The node only after the reachability exchange (ndmonlib mon_xmsg_net_node_reach): a client
     * that sent before it had its first request after the server's first answer dropped as a repeat
     * (fa_link_app, 2026-12-09: Flags1 0000 twice). 0 while the exchange is under way: ndmonlib asks
     * again at its next step; mon_xmsg_net's tick stops the link by name when no reply comes in 5 s. */
    const int rc = mon_xmsg_net_node_reach(x->net, x->set.remote_number, node);
    return (rc == 1) ? 1 : (rc == 0) ? 0 : -1;
}

static int fa_alive(void *ctx, const char *system)
{
    SxXlink *x = ctx;
    (void)system;
    return x->net != NULL && SDL_GetAtomicInt(&x->quit) == 0;
}

static uint32_t fa_now(void *ctx)
{
    (void)ctx;
    return (uint32_t)SDL_GetTicks();
}

static void fa_wake(void *ctx)
{
    SxXlink *x = ctx;
    sx_kernel_news(x->k);
}

/* After every kernel call (sx_kernel_add_after), on the kernel thread. */
static void fa_after(void *ctx)
{
    (void)ctx;
    mon_fa_client_step();
}
#endif

static int start_call(void *arg)
{
    SxXlink *x = arg;
    MonXmsg *k = mon_xmsg_system();
    const char *why = "";
    x->net = mon_xmsg_net_create(k);
    if (x->net == NULL)
    {
        (void)snprintf(x->stop, sizeof x->stop, "the XMSG network could not be made (memory)");
        return -1;
    }
    const MonXmsgLinkIo io = {x, link_write};
    const MonXmsgFrameIo fio = {x, hub_send_frame};
    if ((x->set.mode == SX_XLINK_HUB)
            ? mon_xmsg_net_link_add_ndeth(x->net, x->set.logical_unit, x->set.link_id,
                                          x->set.remote_number, &fio) != 1
            : mon_xmsg_net_link_add(x->net, x->set.logical_unit, &io) != 1)
    {
        (void)snprintf(x->stop, sizeof x->stop, "ndmonlib took no link on logical unit %u",
                       (unsigned)x->set.logical_unit);
        return -1;
    }
    if (mon_xrout_define_remote(k, x->set.remote_name, x->set.remote_number, &why) != 1)
    {
        (void)snprintf(x->stop, sizeof x->stop, "%s", why);
        return -1;
    }
#ifdef SX_HAVE_FA_CLIENT
    const MonFaClientHost host = {x, fa_reach, fa_now, fa_wake, fa_alive};
    mon_fa_client_set_host(&host);
    if (sx_kernel_add_after(x->k, fa_after, x) != 0)
    {
        (void)snprintf(x->stop, sizeof x->stop, "the kernel has no place left for the file client's step");
        return -1;
    }
#endif
    if (x->set.mode == SX_XLINK_LISTEN &&
        xmsg_tcp_listen(&x->tcp, x->set.address, x->set.port) != XMSG_OK)
    {
        (void)snprintf(x->stop, sizeof x->stop, "cannot listen on %s port %u (in use?)",
                       x->set.address, (unsigned)x->set.port);
        return -1;
    }
    return 0;
}

/* "hub": send what waits and take every whole frame that came. A closed line is lost as on HDLC
 * (the line is dialled again); 0, or -1 when ndmonlib stopped by name. */
static int hub_poll(SxXlink *x, uint32_t now_ms, bool *got)
{
    x->frame_now_ms = now_ms;
    x->frame_status = 1;
    x->frame_why = "";
    x->frame_got = false;
    const int rc = xmsg_reth_poll(&x->reth, on_hub_frame, x);
    *got = *got || x->frame_got;
    if (x->frame_status != 1)
    {
        stop_with(x, x->frame_why);
        return -1;
    }
    if (rc != XMSG_OK)
    {
        xmsg_tcp_close(&x->tcp);
        (void)mon_xmsg_net_link_lost(x->net, x->set.logical_unit);
        x->lost = true;
        SDL_Log("XMSG link: the line to the hub was lost");
        x->next_dial_ms = (uint64_t)SDL_GetTicks() + XLINK_REDIAL_MS;
    }
    return 0;
}

static int poll_call(void *arg)
{
    SxXlink *x = arg;
    const uint64_t now = SDL_GetTicks();
    const uint32_t now_ms = (uint32_t)now;
    const char *why = "";
    if (!xmsg_tcp_connected(&x->tcp) && x->had_peer && !x->lost)
    {
        /* The line was up and is gone: the link goes down without a frame and XROUT answers a
         * letter for the other system with "not available" until it is back (ndmonlib
         * mon_xmsg_net_link_lost; nd-lang docs/measurements/xmsg-link-drop-lane2-2026-12-12.md
         * section 1). This side listens or dials again below. */
        (void)mon_xmsg_net_link_lost(x->net, x->set.logical_unit);
        x->lost = true;
        SDL_Log("XMSG link: the TCP line to the other system was lost");
        x->next_dial_ms = now + XLINK_REDIAL_MS;
    }
    if (!xmsg_tcp_connected(&x->tcp))
    {
        if (x->set.mode == SX_XLINK_LISTEN)
        {
            const int a = xmsg_tcp_accept(&x->tcp);
            if (a < 0)
            {
                stop_with(x, "accept failed on the listening socket");
                return -1;
            }
            x->had_peer = x->had_peer || (a == 1);
            /* The line is back: a side that ran START-LINK sends SABM again by itself, with no
             * START-LINK typed (both lane-2 SINTRANs did; the page above, section 2). */
            if (a == 1 && x->lost)
            {
                if (mon_xmsg_net_link_back(x->net, x->set.logical_unit, now_ms) != 1)
                {
                    stop_with(x, "the link could not start again after the line came back");
                    return -1;
                }
                x->lost = false;
                SDL_Log("XMSG link: the TCP line is back, the link starts again");
            }
            /* A peer accepted: this side starts the link too (START-LINK, SABM), as the dialling
             * side does after its connect. libxmsg_tcp/xmsg_tcp.h: "when a peer appears, call
             * xmsg_node_link_start()". On lane 2 both SINTRANs ran START-LINK and both sent SABM
             * (nd-lang docs/measurements/connect-to-remote-lane2-2026-12-08.md, link start). */
            if (a == 1 && !x->started)
            {
                if (mon_xrout_start_link(mon_xmsg_system(), x->set.logical_unit, &why) != 1)
                {
                    stop_with(x, why);
                    return -1;
                }
                x->started = true;
            }
        }
        else if ((!x->started || x->lost) && now >= x->next_dial_ms)
        {
            const bool now_up = xmsg_tcp_connect(&x->tcp, x->set.address, x->set.port) == XMSG_OK;
            /* "hub": the RETH greeting goes first, before any frame (xmsg_reth.h). */
            if (now_up && x->set.mode == SX_XLINK_HUB &&
                xmsg_reth_start(&x->reth, &x->tcp) != XMSG_OK)
            {
                stop_with(x, "the RETH stream to the hub could not start");
                return -1;
            }
            if (now_up && x->lost)
            {
                /* The line is back (section 2 of the page above): SABM again, no START-LINK. */
                if (mon_xmsg_net_link_back(x->net, x->set.logical_unit, now_ms) != 1)
                {
                    stop_with(x, "the link could not start again after the line came back");
                    return -1;
                }
                x->lost = false;
                SDL_Log("XMSG link: the TCP line is back, the link starts again");
            }
            else if (xmsg_tcp_connected(&x->tcp))
            {
                if (mon_xrout_start_link(mon_xmsg_system(), x->set.logical_unit, &why) != 1)
                {
                    stop_with(x, why);
                    return -1;
                }
                x->started = true;
                x->had_peer = true;
            }
            else
            {
                x->next_dial_ms = now + XLINK_REDIAL_MS;
            }
        }
    }
    uint8_t buf[2048];
    bool got = false;
    if (x->set.mode == SX_XLINK_HUB && xmsg_tcp_connected(&x->tcp))
    {
        if (hub_poll(x, now_ms, &got) != 0)
        {
            return -1;
        }
    }
    while (x->set.mode != SX_XLINK_HUB && xmsg_tcp_connected(&x->tcp))
    {
        const int n = xmsg_tcp_recv(&x->tcp, buf, sizeof buf);
        if (n == 0)
        {
            break;
        }
        if (n < 0)
        {
            /* The other side closed the line (xmsg_tcp_recv dropped it): the link is lost as at
             * the top of this step, and the line is taken again when it comes back. */
            (void)mon_xmsg_net_link_lost(x->net, x->set.logical_unit);
            x->lost = true;
            SDL_Log("XMSG link: the TCP line to the other system was lost");
            x->next_dial_ms = now + XLINK_REDIAL_MS;
            break;
        }
        if (mon_xmsg_net_input(x->net, x->set.logical_unit, buf, (size_t)n, now_ms, &why) != 1)
        {
            stop_with(x, why);
            return -1;
        }
        got = true;
    }
    if (got && x->set.on_input != NULL)
    {
        x->set.on_input(x->set.on_input_ctx);
    }
    if (mon_xmsg_net_tick(x->net, now_ms, &why) != 1)
    {
        stop_with(x, why);
        return -1;
    }
    /* "hub": what the tick sent goes out now, not one step later. */
    if (x->set.mode == SX_XLINK_HUB && xmsg_tcp_connected(&x->tcp))
    {
        bool more = false;
        if (hub_poll(x, now_ms, &more) != 0)
        {
            return -1;
        }
        if (more && x->set.on_input != NULL)
        {
            x->set.on_input(x->set.on_input_ctx);
        }
    }
    return 0;
}

static int end_call(void *arg)
{
    SxXlink *x = arg;
#ifdef SX_HAVE_FA_CLIENT
    sx_kernel_remove_after(x->k, fa_after, x);
    mon_fa_client_set_host(NULL);
    sx_kernel_news(x->k); /* a terminal still waiting asks again and gets the stop */
#endif
    xmsg_tcp_close(&x->tcp);
    mon_xmsg_net_destroy(x->net);
    x->net = NULL;
    return 0;
}

static int SDLCALL xlink_thread(void *data)
{
    SxXlink *x = data;
    while (SDL_GetAtomicInt(&x->quit) == 0)
    {
        int res = 0;
        if (sx_kernel_call(x->k, poll_call, x, &res) != 0)
        {
            break; /* the kernel is stopping */
        }
        SDL_Delay(SX_XLINK_POLL_MS);
    }
    return 0;
}

SxXlink *sx_xlink_start(SxKernel *k, const SxXlinkSetting *s, char *why, size_t why_size)
{
    SxXlink *x = SDL_calloc(1, sizeof *x);
    if (x == NULL)
    {
        (void)snprintf(why, why_size, "no memory");
        return NULL;
    }
    x->k = k;
    x->set = *s;
    xmsg_tcp_init(&x->tcp);
    x->port = xmsg_tcp_port(&x->tcp);
    x->lock = SDL_CreateMutex();
    int res = -1;
    if (x->lock == NULL || sx_kernel_call(k, start_call, x, &res) != 0 || res != 0)
    {
        (void)snprintf(why, why_size, "%s", x->stop[0] ? x->stop : "the kernel did not run it");
        (void)sx_kernel_call(k, end_call, x, NULL);
        SDL_DestroyMutex(x->lock);
        SDL_free(x);
        return NULL;
    }
    x->thread = SDL_CreateThread(xlink_thread, "xlink", x);
    if (x->thread == NULL)
    {
        (void)snprintf(why, why_size, "its thread could not be made");
        (void)sx_kernel_call(k, end_call, x, NULL);
        SDL_DestroyMutex(x->lock);
        SDL_free(x);
        return NULL;
    }
    return x;
}

void sx_xlink_stop(SxXlink *x)
{
    if (x == NULL)
    {
        return;
    }
    SDL_SetAtomicInt(&x->quit, 1);
    SDL_WaitThread(x->thread, NULL);
    (void)sx_kernel_call(x->k, end_call, x, NULL);
    SDL_DestroyMutex(x->lock);
    SDL_free(x);
}

void sx_xlink_stop_text(SxXlink *x, char *out, size_t n)
{
    if (x == NULL)
    {
        (void)snprintf(out, n, "no link");
        return;
    }
    SDL_LockMutex(x->lock);
    (void)snprintf(out, n, "%s", x->stop);
    SDL_UnlockMutex(x->lock);
}
