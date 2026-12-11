/*
 * fa.c - the COSMOS file server as a sintranx service (see fa.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "fa.h"
#include "mon_fa_service.h"
#include "mon_xmsg.h"

/* One file server a process: there is one XMSG kernel (mon_xmsg_system). Every field is used
 * only on the kernel thread, except services (set once before any start). The MonFaService is
 * zeroed once, as a static, as mon_fa_service_start asks. */
static struct
{
    SxServices *services;
    SxKernel *k; /* the kernel the after function was added to */
    MonFaService svc;
    bool running;
    bool in_after;
    uint64_t seen; /* the XMSG event counter when last served */
    char stop[300];
} s_fa;

/* A setting's hexadecimal word: 1 to 4 hex digits, not 0 (mon_fa_service_start refuses 0). */
static int hex_word(const char *name, const char *text, uint16_t *out, char *why, size_t whyn)
{
    if (text == NULL || text[0] == '\0')
    {
        (void)snprintf(why, whyn, "the setting %s is not set (hexadecimal, required)", name);
        return -1;
    }
    unsigned v = 0;
    size_t n = 0;
    for (; text[n] != '\0'; n++)
    {
        const char c = text[n];
        unsigned d;
        if (c >= '0' && c <= '9')
        {
            d = (unsigned)(c - '0');
        }
        else if (c >= 'A' && c <= 'F')
        {
            d = (unsigned)(c - 'A') + 10u;
        }
        else if (c >= 'a' && c <= 'f')
        {
            d = (unsigned)(c - 'a') + 10u;
        }
        else
        {
            n = 5u; /* not a hex digit */
            break;
        }
        v = (v << 4) | d;
    }
    if (n > 4u || v == 0u)
    {
        (void)snprintf(why, whyn, "the setting %s is \"%.20s\": 1 to 4 hexadecimal digits, not 0",
                       name, text);
        return -1;
    }
    *out = (uint16_t)v;
    return 0;
}

static void after_call(void *ctx);

/* The server stopped (text: a case it stopped by name, kept and logged; NULL: a stop asked for):
 * the after function taken away, the whole server stopped. On the kernel thread. */
static void stop_on_kernel(const char *text)
{
    if (text != NULL)
    {
        (void)snprintf(s_fa.stop, sizeof s_fa.stop, "%s", text);
        SDL_Log("COSMOS file server stopped: %s", text);
    }
    /* Stopped by itself (BUGS S64): the service manager is told, so the Services tool shows
     * FASERV stopped with this text. Not for a stop asked for (text NULL): the manager runs it. */
    const bool by_itself = text != NULL && s_fa.running;
    sx_kernel_remove_after(s_fa.k, after_call, NULL);
    if (s_fa.running)
    {
        mon_fa_service_stop(&s_fa.svc);
        s_fa.running = false;
    }
    if (by_itself && s_fa.services != NULL)
    {
        (void)sx_services_ended(s_fa.services, SX_FA_SERVICE, text);
    }
}

/* sx_kernel_add_after: XROUT, then the file server, while the event counter moves. A letter to
 * XROUT does not move the counter (mon_xmsg.h, mon_xmsg_send_xrout), so both run once after every
 * call, as tad.c does for TADADM. */
static void after_call(void *ctx)
{
    (void)ctx;
    MonXmsg *k = mon_xmsg_system();
    if (!s_fa.running || s_fa.in_after || k == NULL)
    {
        return;
    }
    s_fa.in_after = true;
    for (int i = 0; i < 64 && s_fa.running; i++)
    {
        const uint64_t ev = mon_xmsg_events(k);
        if (i > 0 && ev == s_fa.seen)
        {
            break;
        }
        s_fa.seen = ev;
        const char *why = NULL;
        if (mon_xrout_serve(k, &why) != 1)
        {
            char text[300];
            (void)snprintf(text, sizeof text, "XROUT: %s", (why != NULL) ? why : "(no text)");
            stop_on_kernel(text);
            break;
        }
        if (mon_fa_service_run(&s_fa.svc, &why) != MON_FA_OK)
        {
            stop_on_kernel((why != NULL) ? why : "the file server stopped without a text");
            break;
        }
    }
    s_fa.in_after = false;
}

typedef struct
{
    SxKernel *k;
    MonFaServiceConfig cfg;
    char out[300]; /* where, or why */
} StartJob;

static int start_call(void *arg)
{
    StartJob *j = arg;
    MonXmsg *k = mon_xmsg_system();
    if (s_fa.running)
    {
        (void)snprintf(j->out, sizeof j->out, "the file server is running already");
        return -1;
    }
    if (k == NULL)
    {
        (void)snprintf(j->out, sizeof j->out, "the XMSG kernel is not running");
        return -1;
    }
    s_fa.stop[0] = '\0';
    const char *why = NULL;
    if (mon_fa_service_start(&s_fa.svc, k, &j->cfg, &why) != MON_FA_OK)
    {
        (void)snprintf(j->out, sizeof j->out, "%s", (why != NULL) ? why : "its start stopped");
        return -1;
    }
    /* XROUT answers the XSNAM letter; the server reads the answer. A few rounds, as ndmonlib's
     * test_fa_service.c settle() does. */
    for (int i = 0; i < 4 && s_fa.svc.phase != MON_FA_SVC_SERVING; i++)
    {
        if (mon_xrout_serve(k, &why) != 1 || mon_fa_service_run(&s_fa.svc, &why) != MON_FA_OK)
        {
            mon_fa_service_stop(&s_fa.svc);
            (void)snprintf(j->out, sizeof j->out, "naming *FA-SERVER stopped: %s",
                           (why != NULL) ? why : "(no text)");
            return -1;
        }
    }
    if (s_fa.svc.phase != MON_FA_SVC_SERVING)
    {
        mon_fa_service_stop(&s_fa.svc);
        (void)snprintf(j->out, sizeof j->out, "XROUT did not answer the XSNAM letter for *FA-SERVER");
        return -1;
    }
    if (sx_kernel_add_after(j->k, after_call, NULL) != 0)
    {
        mon_fa_service_stop(&s_fa.svc);
        (void)snprintf(j->out, sizeof j->out, "no free place among the kernel's after functions");
        return -1;
    }
    s_fa.k = j->k;
    s_fa.running = true;
    s_fa.seen = mon_xmsg_events(k);
    (void)snprintf(j->out, sizeof j->out, "*FA-SERVER port %04X", (unsigned)s_fa.svc.port);
    return 0;
}

int sx_fa_start(SxKernel *k, const char *token, const char *first, char *where, size_t wheren,
                char *why, size_t whyn)
{
    StartJob j;
    memset(&j, 0, sizeof j);
    j.k = k;
    j.cfg.enabled = true;
    if (hex_word("token", token, &j.cfg.token, why, whyn) != 0 ||
        hex_word("conversation", first, &j.cfg.first_conversation, why, whyn) != 0)
    {
        return -1;
    }
    int rc = -1;
    if (sx_kernel_call(k, start_call, &j, &rc) != 0)
    {
        (void)snprintf(why, whyn, "the kernel thread did not take the call");
        return -1;
    }
    (void)snprintf(rc == 0 ? where : why, rc == 0 ? wheren : whyn, "%s", j.out);
    return rc;
}

static int stop_call(void *arg)
{
    (void)arg;
    stop_on_kernel(NULL);
    return 0;
}

void sx_fa_stop(SxKernel *k)
{
    (void)sx_kernel_call(k, stop_call, NULL, NULL);
}

static int serving_call(void *arg)
{
    (void)arg;
    return (s_fa.running && s_fa.svc.phase == MON_FA_SVC_SERVING) ? 1 : 0;
}

bool sx_fa_serving(SxKernel *k)
{
    int rc = 0;
    return sx_kernel_call(k, serving_call, NULL, &rc) == 0 && rc == 1;
}

typedef struct
{
    char *out;
    size_t n;
} TextJob;

static int stop_text_call(void *arg)
{
    TextJob *j = arg;
    (void)snprintf(j->out, j->n, "%s", s_fa.stop);
    return 0;
}

void sx_fa_stop_text(SxKernel *k, char *out, size_t n)
{
    if (out == NULL || n == 0)
    {
        return;
    }
    out[0] = '\0';
    TextJob j = {out, n};
    (void)sx_kernel_call(k, stop_text_call, &j, NULL);
}

/* The conversations: "conversation on port XXXX" for each seat with a session port. */
typedef struct
{
    char *names;
    size_t size;
    size_t count;
} UsersJob;

static int users_call(void *arg)
{
    UsersJob *j = arg;
    size_t used = 0;
    j->names[0] = '\0';
    for (unsigned i = 0; s_fa.running && i < MON_FA_SEATS; i++)
    {
        const uint16_t port = mon_fa_service_seat_port(&s_fa.svc, i);
        if (port == 0u)
        {
            continue;
        }
        const int w = snprintf(j->names + used, j->size - used, "%sconversation on port %04X",
                               (j->count > 0) ? ", " : "", (unsigned)port);
        used = (w > 0 && (size_t)w < j->size - used) ? used + (size_t)w : used;
        j->count++;
    }
    return 0;
}

/* ---- the service (services.h) ---- */

static int service_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    SxKernel *k = ctx;
    SxServiceRecord r;
    if (sx_services_record(s_fa.services, SX_FA_SERVICE, &r) != 0)
    {
        (void)snprintf(why, whyn, "no record for %s", SX_FA_SERVICE);
        return -1;
    }
    if (sx_fa_start(k, sx_service_param(&r, "token"), sx_service_param(&r, "conversation"),
                    where, wheren, why, whyn) != 0)
    {
        SDL_Log("COSMOS file server: not started: %s", why);
        return -1;
    }
    SDL_Log("COSMOS file server: %s", where);
    return 0;
}

static void service_stop(void *ctx, const char *text)
{
    (void)text; /* a conversation is not told; its session port is closed */
    sx_fa_stop(ctx);
    SDL_Log("COSMOS file server: stopped");
}

static size_t service_users(void *ctx, char *names, size_t size)
{
    UsersJob j = {names, size, 0};
    names[0] = '\0';
    (void)sx_kernel_call(ctx, users_call, &j, NULL);
    return j.count;
}

int sx_fa_service_add(SxServices *services, SxServiceFiles *files, SxKernel *k)
{
    char why[512] = "";
    if (services == NULL || k == NULL)
    {
        return -1;
    }
    s_fa.services = services;
    SxServiceRecord r = {.name = SX_FA_SERVICE,
                         .what = "COSMOS file server",
                         .start = SX_SERVICE_MANUAL,
                         .program = SX_FA_PROGRAM};
    const int got = (files != NULL) ? sx_service_files_load(files, SX_FA_SERVICE, &r, why,
                                                            sizeof why)
                                    : 0;
    if (got < 0)
    {
        SDL_Log("COSMOS file server: service record refused, not started at boot: %s", why);
        r.start = SX_SERVICE_MANUAL;
    }
    else if (got == 0 && files != NULL)
    {
        (void)snprintf(r.comment, sizeof r.comment,
                       "token and conversation: hexadecimal, required. Real servers used "
                       "token 90BB (D102) and 9081 (D100); how one picks it is not known.");
        if (sx_service_files_save(files, &r, why, sizeof why) != 0)
        {
            SDL_Log("COSMOS file server: SINTRANX/services/%s.json not made: %s", SX_FA_SERVICE,
                    why);
        }
    }
    const SxServiceOps ops = {service_start, service_stop, service_users, k};
    if (sx_services_add(services, &r, &ops, why, sizeof why) != 0)
    {
        SDL_Log("COSMOS file server: %s", why);
        return -1;
    }
    return 0;
}
