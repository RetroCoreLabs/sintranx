/*
 * ssh_begin.c - starting the ssh server from main() (see ssh.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "password.h"
#include "ssh.h"
#include "ssh_setting.h"

static SxSshAnswer check_password(void *ctx, const char *user, const char *text)
{
    switch (sx_password_check(ctx, user, text))
    {
    case SX_PASSWORD_RIGHT:
        return SX_SSH_RIGHT;
    case SX_PASSWORD_WRONG:
        return SX_SSH_WRONG;
    case SX_PASSWORD_NO_USER:
        return SX_SSH_NO_USER;
    case SX_PASSWORD_NONE:
        return SX_SSH_NO_PASSWORD;
    case SX_PASSWORD_WORD_ONLY:
        return SX_SSH_WORD_ONLY;
    default:
        return SX_SSH_CANNOT;
    }
}

SxSsh *sx_ssh_begin(int argc, char *const argv[], const SxSshHost *host)
{
    SxSshOptions opt;
    char why[512];
    if (sx_ssh_options(argc, argv, &opt, why, sizeof why) != 0)
    {
        SDL_Log("ssh: not started: %s", why);
        return NULL;
    }
    /* Asked for on the command line: the setting is not looked at. */
    if (!opt.on && host->runner != NULL &&
        sx_ssh_setting(sx_runner_kernel(host->runner), &opt, why, sizeof why) != 0)
    {
        SDL_Log("ssh: not started: %s", why);
        return NULL;
    }
    if (!opt.on)
    {
        return NULL;
    }
    SxSshHost with = *host;
    if (with.check == NULL)
    {
        with.check = check_password;
        with.ctx = host->runner;
    }
    SxSsh *s = sx_ssh_start(&opt, &with, why, sizeof why);
    if (s == NULL)
    {
        SDL_Log("ssh: not started: %s", why);
    }
    return s;
}

/* ---- the ssh server as a service (services.h) ---- */

/* One ssh server a process. Its server pointer is used only by the start and the stop, which
 * the service manager never lets run at the same time (its states). */
static struct
{
    SxSshHost host;
    SxServices *services; /* where the record is read at each start */
    SxSshOptions given;   /* from the command line */
    bool from_line;     /* the command line asked for the server */
    SxSsh *ssh;
} s_service;

static int service_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    (void)ctx;
    SxSshOptions opt = s_service.given;
    SxServiceRecord r;
    if (!s_service.from_line && sx_services_record(s_service.services, SX_SSH_SERVICE, &r) == 0)
    {
        /* The record's parameters (checked when set: whole port 1 to 65535, an address). */
        const char *port = sx_service_param(&r, "port");
        const char *address = sx_service_param(&r, "address");
        char *end = NULL;
        const unsigned long p = (port != NULL) ? strtoul(port, &end, 10) : SX_SSH_PORT;
        if (port != NULL && (end == port || *end != '\0' || p == 0 || p > 65535))
        {
            (void)snprintf(why, whyn, "the port parameter \"%s\" is not a port (1 to 65535)",
                           port);
            SDL_Log("ssh: not started: %s", why);
            return -1;
        }
        opt.port = (unsigned)p;
        (void)snprintf(opt.address, sizeof opt.address, "%s",
                       (address != NULL) ? address : SX_SSH_ADDRESS);
    }
    s_service.ssh = sx_ssh_start(&opt, &s_service.host, why, whyn);
    if (s_service.ssh == NULL)
    {
        SDL_Log("ssh: not started: %s", why);
        return -1;
    }
    (void)snprintf(where, wheren, "%.15s:%u", opt.address, sx_ssh_port(s_service.ssh));
    return 0;
}

static void service_stop(void *ctx, const char *text)
{
    (void)ctx;
    SxSsh *s = s_service.ssh;
    s_service.ssh = NULL;
    sx_ssh_shut_down(s, text);
    SDL_Log("ssh: stopped");
}

/* The users connected: the log-in sessions of kind ssh that have not ended. */
static size_t service_users(void *ctx, char *names, size_t size)
{
    (void)ctx;
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(s_service.host.logins, list, SX_LOGINS_MAX);
    size_t count = 0;
    size_t used = 0;
    names[0] = '\0';
    for (size_t i = 0; i < n && i < SX_LOGINS_MAX; i++)
    {
        if (list[i].kind != SX_LOGIN_SSH || list[i].state == SX_LOGIN_ENDING)
        {
            continue;
        }
        const int w = snprintf(names + used, size - used, "%s%s over ssh",
                               (count > 0) ? ", " : "", list[i].user);
        used = (w > 0 && (size_t)w < size - used) ? used + (size_t)w : used;
        count++;
    }
    return count;
}

/* The ssh server's record: SINTRANX/services/SSH.json in the root; made once from SSH:SXCF ON=
 * when there is none. */
static void service_record(SxServiceFiles *files, const SxSshHost *host, SxServiceRecord *r)
{
    char why[512] = "";
    const int got = (files != NULL) ? sx_service_files_load(files, SX_SSH_SERVICE, r, why,
                                                            sizeof why)
                                    : 0;
    if (got == 1 && strcmp(r->program, SX_SSH_PROGRAM) != 0)
    {
        SDL_Log("ssh: SINTRANX/services/SSH.json: PROGRAM is %s, not %s; not started at boot",
                r->program, SX_SSH_PROGRAM);
    }
    if (got == 1)
    {
        r->start = (strcmp(r->program, SX_SSH_PROGRAM) == 0) ? r->start : SX_SERVICE_MANUAL;
        return;
    }
    if (got < 0)
    {
        SDL_Log("ssh: service record refused, not started at boot: %s", why);
        return; /* the file is left as it is; MANUAL in this run */
    }
    SxSshOptions setting = s_service.given;
    setting.on = false;
    if (host->runner != NULL &&
        sx_ssh_setting(sx_runner_kernel(host->runner), &setting, why, sizeof why) != 0)
    {
        SDL_Log("ssh: %s", why);
        setting.on = false;
    }
    r->start = setting.on ? SX_SERVICE_BOOT : SX_SERVICE_MANUAL;
    /* port and address as SSH:SXCF gave them, else 22 and 127.0.0.1 (sx_ssh_options' default). */
    char port[16];
    (void)snprintf(port, sizeof port, "%u", setting.port);
    if (sx_service_param_set(r, "port", port, why, sizeof why) != 0 ||
        sx_service_param_set(r, "address", setting.address, why, sizeof why) != 0)
    {
        SDL_Log("ssh: %s", why);
    }
    if (files != NULL && sx_service_files_save(files, r, why, sizeof why) != 0)
    {
        SDL_Log("ssh: SINTRANX/services/SSH.json not made: %s", why);
    }
    else if (files != NULL)
    {
        SDL_Log("ssh: SINTRANX/services/SSH.json made from SSH:SXCF: START=%s",
                setting.on ? "BOOT" : "MANUAL");
    }
}

int sx_ssh_service_add(SxServices *services, SxServiceFiles *files, int argc, char *const argv[],
                       const SxSshHost *host)
{
    char why[512];
    if (services == NULL || host == NULL)
    {
        return -1;
    }
    if (sx_ssh_options(argc, argv, &s_service.given, why, sizeof why) != 0)
    {
        SDL_Log("ssh: not started: %s", why);
        return -1;
    }
    s_service.from_line = s_service.given.on;
    s_service.services = services;
    s_service.host = *host;
    if (s_service.host.check == NULL)
    {
        s_service.host.check = check_password;
        s_service.host.ctx = host->runner;
    }
    SxServiceRecord r = {.name = SX_SSH_SERVICE,
                         .what = "ssh server",
                         .start = SX_SERVICE_MANUAL,
                         .program = SX_SSH_PROGRAM};
    service_record(files, host, &r);
    const SxServiceOps ops = {service_start, service_stop, service_users, NULL};
    if (sx_services_add(services, &r, &ops, why, sizeof why) != 0)
    {
        SDL_Log("ssh: %s", why);
        return -1;
    }
    /* Asked for on the command line (--ssh, --ssh-port, --ssh-address): main starts it at this
     * boot with every --start-service (sx_services_options), the record left as it is. */
    return 0;
}
