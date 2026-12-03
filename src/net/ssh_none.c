/*
 * ssh_none.c - sintranx built without the ssh server (SX_SSH off): asked for, it says so.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <SDL3/SDL.h>

#include "ssh.h"

SxSsh *sx_ssh_begin(int argc, char *const argv[], const SxSshHost *host)
{
    (void)host;
    for (int i = 1; i < argc; i++)
    {
        if (SDL_strncmp(argv[i], "--ssh", 5) == 0)
        {
            SDL_Log("%s: this sintranx was built without the ssh server", argv[i]);
        }
    }
    return NULL;
}

int sx_ssh_service_add(SxServices *services, SxServiceFiles *files, int argc, char *const argv[],
                       const SxSshHost *host)
{
    (void)services;
    (void)files;
    (void)sx_ssh_begin(argc, argv, host); /* says so when the server is asked for */
    return -1;
}

void sx_ssh_stop(SxSsh *s)
{
    (void)s;
}

void sx_ssh_shut_down(SxSsh *s, const char *text)
{
    (void)s;
    (void)text;
}
