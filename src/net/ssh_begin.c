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
    SxSshOptions given; /* from the command line */
    bool from_line;     /* the command line asked for the server */
    SxSsh *ssh;
} s_service;

static int service_start(void *ctx, char *where, size_t wheren, char *why, size_t whyn)
{
    (void)ctx;
    SxSshOptions opt = s_service.given;
    if (!s_service.from_line && s_service.host.runner != NULL &&
        sx_ssh_setting(sx_runner_kernel(s_service.host.runner), &opt, why, whyn) != 0)
    {
        return -1;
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

int sx_ssh_service_add(SxServices *services, int argc, char *const argv[], const SxSshHost *host)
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
    s_service.host = *host;
    if (s_service.host.check == NULL)
    {
        s_service.host.check = check_password;
        s_service.host.ctx = host->runner;
    }
    SxSshOptions boot = s_service.given;
    /* Asked for on the command line: the setting is not looked at. */
    if (!boot.on && host->runner != NULL &&
        sx_ssh_setting(sx_runner_kernel(host->runner), &boot, why, sizeof why) != 0)
    {
        SDL_Log("ssh: not started at boot: %s", why);
        boot.on = false;
    }
    SxServiceRecord r = {.name = SX_SSH_SERVICE,
                         .what = "ssh server",
                         .start = boot.on ? SX_SERVICE_BOOT : SX_SERVICE_MANUAL};
    const SxServiceOps ops = {service_start, service_stop, service_users, NULL};
    if (sx_services_add(services, &r, &ops, why, sizeof why) != 0)
    {
        SDL_Log("ssh: %s", why);
        return -1;
    }
    return 0;
}
