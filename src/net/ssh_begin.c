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
